# Game ↔ AI server protocol (v70)

## Versions

The game and server share a protocol version. Keep `PROTOCOL_VERSION` in [protocol/core.py](../server/src/gothic_ai/protocol/core.py) and `ProtocolVersion` in [aibridge.cpp](../Jivat/ai_bridge/aibridge.cpp) in sync. Update this document's heading and the version table at the same time.

### Reserving a number

Concurrent sessions have picked the same number while another PR was pending. Reserve a number as soon as you need one.

1. Choose the next number after both the last version in the table and the highest reservation.
2. Add `vN — reserved: <branch>` to the list below in a small PR to `main`. Change only this document. The session making the reservation merges it immediately, before finishing the implementation.
3. If the reservation conflicts with `main`, someone else has taken that number. Update from `main` and choose the next one.
4. In the implementation PR, remove the reservation and add a row to the table. Release an unused reservation in another small PR.

Reservations

None.

### Changes by version

| Version | Changes | Section |
|---|---|---|
| v1 | framework: `hello`, world load, capture NPC (`attach` / `detach`), `snapshot`, actions and `action_result`, `perception`, `ping` | [Game → server](#game--server), [Server → game](#server--game) |
| v2 | talk to the model, then in the chat window: `player_text`, `say`, `line_started`, `chat_status` | [Conversation and lines](#conversation-and-lines-v7) |
| v3 |  NPC actions on model tools: inventory and neighbors in the picture, end `follow`, `chat_end` | [Action](#action) |
| v4 | storage and memory (`session`, `saved`, `memory`), push-to-talk (`ptt_*`, `transcript`), debugging `debug` | [Sessions and memory](#sessions-and-memory), [Voice](#voice-push-to-talk) |
| v5 | NPC off-the-speak: `npc_roster`, `npc_event`, `npc_act`, `npc_idle` | [Planner NPC](#planner-npc-v5) |
| v6 | threats from others and hero weapons in `npc_event`, containing threats to the behavioral model `fight`, `flee`, `say_svm`, `start_activity`, `set_routine`, free NPC speech on the go | [Planner NPC](#planner-npc-v5) |
| v7 | windowless conversation: the addressee selects the server, the input bar and the T key anywhere, `hush`, the state and movement of NPC in the `npc_roster` | [Conversation and lines](#conversation-and-lines-v7) |
| v8 | story graph: the game asks him what dialogues to show, edits `graph_patch`; world-class (`story_effect`) | [Story graph](#story-graph-v8), [Director's hands](#the-directors-hands-in-the-world-v8) |
| v9 |  NPC face on the mood of the line (`say.mood`) | [Server → game](#server--game) |
| v10 | deal-window | [Deals](#deals-v10) |
| v11 | perception NPC (`npc_view`) | [Perception NPC](#perception-npc-v11) |
| v12 | when and where: playtime in form, the point of everyone you see; vision in `story_state` and `story_world` (memory of what you saw) | [Perception NPC](#perception-npc-v11) |
| v13 | necromancer | [Necromancer's response](#necromancers-response-v13) |
| v14 | reaction (`say.filler`) | [Server → game](#server--game) |
| v15 | NPC one-on-one: `say.to`, `hush.line`, `npc_act give`, `start_activity arrive`, `debug npc_goto` | [Planner NPC](#planner-npc-v5) |
| v16 | numeric-flow: `body_watch` / `body_observations` | [npc-body-observations.md](npc-body-observations.md) |
| v17 | rewards and rewards over and above inventory | [Instructions](#instructions-v17) |
| v18 |  NPC: The attitude of each person towards him or her, where each person is from the hero, whom the hero looks at, whom NPC notices out of sight | [Perception NPC](#perception-npc-v11) |
| v19 | not busy: the number was taken by a branch of wolves, in `main` she came as v21 | — |
| v20 |  `calm`: NPC stops fighting with hero and keeps it going (`B_SetAttitude`) | [Director's hands](#the-directors-hands-in-the-world-v8) |
| v21 | wolves hear hero | [Wolves hear the hero](#wolves-hear-the-hero-v21) |
| v22 | objects on the Earth: NPC sees and lifts them; follow-up | [Objects on the ground](#objects-on-the-ground-v22) |
| v23 | programs in the column: operation `program`, `add_node.program`, `story_program` | [Programme programmes](#programme-programmes-v23) |
| v24 | options for response in the director’s dialogues: steps `choice` and `clear_choices`, debugging `choices`, `talk`, `menu`, `menu_pick` | [Story graph](#story-graph-v8) |
| v25 | `story_program.own`: scripting program and edited by the director | [Programme programmes](#programme-programmes-v23) |
| v26 | voice-over NPC (`line_voice`) | [Voice of the director's lines](#voice-of-the-directors-lines-v26) |
| v27 | look-up NPC (`snapshot.npc.gaze`) | [The look in the picture](#the-look-in-the-picture-v27) |
| v28 |  NPC: `npc_chests`, `use_chest` action, debugging `chest_take` | [Chests NPC](#chests-npc-v28) |
| v29 | director variables: `vars` operation in `graph_patch`, debugging `player_take` | [Director's Variables](#directors-variables-v29) |
| v30 | how much does the hero's voice go to each NPC bypassing rocks and walls (`npc_roster.npcs[].heard`); effect `party` | [Hearing voices](#hearing-the-heros-voice-v30), [Hero squad](#hero-squad-v30) |
| v31 |  `knows` effect: A dialogue is considered heard when the script quest is given or counted in a conversation | [story-graph.md](story-graph.md#quests-of-scripts-from-free-conversation--2026-10-15) |
| v32 | where the hero looks (`snapshot.player.ahead`, `right`); in unloading points - communications, roof and room | [Place map](#place-map-v32) |
| v33 | their script symbols: NPC director on the script template, debugging `own_npc` | [Their script symbols](#their-script-symbols-v33) |
| v34 | director: `story_npc` | [Director's character](#directors-character-v34) |
| v35 | director’s triggers: `trigger` operation in `graph_patch`, `trigger_fired`, debugging `triggers` | [Director's Triggers](#directors-triggers-v35) |
| v36 | free-noise NPC: `npc_event noise`, `npc_act investigate` | [Physical noise](#physical-noise-v36) |
| v37 | visible physical traces (`npc_view.traces`), memory of seen footprints and heard noise, play time `npc_event noise` | [Traces in perception](#traces-in-perception-v37) |
| v38 |  `pace` tempo in `go_to_waypoint` (conductor), `start_activity.place` (meetings) | [Action](#action) |
| v39 |  `mission` flag on the subject in the image, `npc_act give` failure on the subject of the mission, `give` effect on NPC  NPC (`to: "npc"`) | [Story graph](#story-graph-v8) |
| v40 | discarded items: trace of `broken` in `npc_view.traces` | [The wreckage](#the-wreckage-v40) |
| v41 |  API, body lease and a single arbitrator | [npc-body-api.md](npc-body-api.md) |
| v42 | hero's affairs, owners and witnesses (`hero_deed`) | [Hero affairs](#hero-affairs-v42) |
| v43 | battle-fighting: `Look.combat_target`, `fighting`, `npc_threat`; visibility of hostile monsters to the companion up to 40 m;  `fight/flee` with its own SVM line | [Perception NPC](#perception-npc-v11), [Planner NPC](#planner-npc-v5) |
| v44 | retention of hero cases for rules, cause of native battle and projection of witness memory | [Witness reaction](#witness-reaction-v44) |
| v45 | change-list `body_watch` while preserving NPC bottom lease or `acquire_pending`without dropping them identity, applications and sequences of observations | [npc-body-api.md](npc-body-api.md) |
| v46 |  `ASSESSENTERROOM` retention via `threat_control.deeds` for meeting rules, warning without body capture | [Meeting at home](#meeting-at-home-v46) |
| v47 |  NPC: `npc_deed`, `npc_act steal`, and `fight.deed`  `fight.nonlethal`; readiness and range of perception `npc_view.others_damage_ready`, `others_damage_range` | [Things NPC](#things-npc-v47), [Perception NPC](#perception-npc-v11) |
| v48 | transfer from chest to NPC: `story_effect chest_take`; range stealing `npc_view.theft_range`; real-coordinate `story_state.npcs[].pos` | [Transfer from the chest by the end](#transfer-from-the-chest-by-the-end-v48), [Perception NPC](#perception-npc-v11) |
| v49 | `threat_control.bandits`: holding off on a bandit meeting with a hero or companion (`bandit_enemy`, `party_enemy`); quietness rental `hold_verdict.to:"parley"` with `ms` | [Threats to free NPC](#planner-npc-v5) |
| v50 | `svm_mode`  `svm_line`: transferring native SVM lines of people to the server without native sound and subtitle, while saving the AI queue time | [Native cues SVM](#native-cues-svm-v50) |
| v51 | `combat_hit`: actual damage, health and post-impact condition for short lines in combat | [Combat events](#combat-events-v51) |
| v52 | `player_pose` (hero's knees,) `go_to_npc.close`, `play_ani.hold_ms`, animation states in `snapshot` and native radius `npc_view.senses_range` | [Action](#action), [Hero pose](#hero-pose-v52) |
| v53 | `feat_toast`: hero-toast | [Toast of achievement](#toast-of-achievement-v53) |
| v54 | P30 in the engine: `hello.body_net`, `body_acquire.policy:"engine"`, summary `body_policy` | [The politics of fighting in the engine](#the-politics-of-fighting-in-the-engine-v54) |
| v55 | `chronicle_get` → `chronicle`: the fate of the current branch and other fates of passing through forks | [Chronicle data](#chronicle-data-v55) |
| v56 | `fate_end` → `fate_card`: the outcome of fate at any end of the game, up to the three best achievements of the wicket | [Final map](#final-map-v56) |
| v57 | `chronicle.others[].ends`: ends of other destinies with the achievements of this fork | [Chronicle data](#chronicle-data-v55) |
| v58 | human body as a `body` trail in `npc_view.traces` with `npc` dead; on the server - the `trace_found` find and suspicion of evidence | [Body's like a mark](#bodys-like-a-mark-v58) |
| v59 | atomic outcome of NPC: `story_effect knockout{by, loss}` with native knockout or `wound{by, loss, by_loss}` at 120 limit with; HP participants and the missing weapons in response | [Knockout and injuries resulting](#knockout-and-injuries-resulting-v59) |
| v60 | blood as a `blood` trace in `npc_view.traces`: spots in 2 m apart - one footprint; on the server - the find of `trace_found` and the suspicion of attack on evidence; `debug blood` | [Blood is a mark](#blood-is-a-mark-v60) |
| v61 |  `say.cues` facial gestures and a breakthrough of real feeling in lying `say.leak`, anchored according to the statement | [Face gestures and leaking feelings](#face-gestures-and-leaking-feelings-v61) |
| v62 |  `say_audio.words` and `say.words` are `say.text.split()` indices and the beginning/end of a word in seconds from the beginning of the sound of the line | [Time for words](#time-for-words-v62) |
| v63 |  `say_face` is the 52 scale track of ARKit shapes to the line, calculated by Audio2Face from its sound | [Face by sound](#face-by-sound-v63) |
| v64 | `ptt_audio`: live PCM player in silent hero speech track | [Player's live voice](#players-live-voice-v64) |
| v65 | `routine.event_activities` and check `start_activity.catalog_only` on the downloaded directory | [Planner NPC](#planner-npc-v5) |
| v66 | modkit projection: `mod_catalog`, `mod_fact`, Mod objects fields in `snapshot` (`player.mod_items`, `inventory[].canonical_id/uid/props/ai_tags`) | [modkit](#modkit-v66) |
| v67 | the base price per unit in `snapshot.npc.inventory[].value` and `story_state.item_values` | [Deals](#deals-v10) |
| v68 |  `WorldPack` selection in `hello`: `game_id`, `ai_pack`, `ai_overlays[]` for standalone RPG games and add-on overlays `<mod>/ai/` | [WorldPack](#worldpack-v68) |
| v69 | Seamless region crossings and shared position coordinates | [Game → server](#game--server) |
| v70 | Host-routed participant text and voice | [Cooperative speech](#cooperative-speech-v70) |

`ProtocolVersion` the bridge was behind the server number on v22 and with v27 again equal to it.

## Basics

WebSocket, one JSON message per frame, encoding UTF-8. Game (`Jivat/ai_bridge`) – client, AI server (`server/`) – server, by default `ws://127.0.0.1:47817`.

Models: [server/src/gothic_ai/protocol/](../server/src/gothic_ai/protocol/__init__.py) (`core`, `dialogue`, `story`, `crime`, `body`, `modkit`).

Headless runner uses a separate stdio RPC with a field `cmd`; his arena teams don't go out on that WebSocket. [Arena contract](npc-body-arena.md#separate-check-of-response-to-the-attack) describes bench-only `reset.arena.reaction_hold:true` and `arena_reaction_activate`. Preparation is permitted only for `block` or `reset_stress` in lockstep:both NPC common lease, opponent starts the real `AttackFront`, and the first team of the defender waits for a natural periodic snapshot of the actual windup after the first quarter animation update. `reset_stress`  collector allows you to wait until the actual end of the protective animation after the blocked hit; terminal normal `block` is maintained.

`arena_reaction_activate` accept uint64 `session_epoch`, `world_epoch`, `primary_entity_id`, `opponent_entity_id`, `primary_control_generation`, `opponent_control_generation`, `observation_seq`, `issued_game_ms`; `provider` — `native`  `scripted` (Qualification `scripted`), `mode` — `lockstep` or `realtime` (by default `lockstep`). The source must be the same as the current boundary, both lease - to be preserved primary - Be accessible and see opponent in weapon range, opponent – have a true started attack / prehit,  300 HP without hit attempt/damage/block before activation. The answer is a normal runner status with `arena.reaction`; activation errors do not change scheduler.

Native-defender clearly returns as referee with `release_reason=reaction_activation` and runs a regular `ZS_ATTACK`; scripted-defender lease. Realtime starts from current wall clock without accumulated tics; game watch, masks FOV physical flags retain their normal values. Prepared attack and outcome of protection are checked separately for these native events.

**Units:**
- coordinates and distances in units of Gothic (centimeters);
- angle `rot` - in degrees;
-  `t` — `tickCount` of the world in milliseconds.

**Names NPC** — scripter: `NONE_100_XARDAS`. The player means `PLAYER`.

## Setting up the game

| Environment variable | Default | What it does |
|---|---|---|
| `GOTHIC_AI_URL` | `ws://127.0.0.1:47817` | server address |
| `GOTHIC_AI` | — | `0` bridge-off |
| `JIVAT_BODY_NET` | `~/.local/share/gothic-ai/body/nets/p30.bodynet` | `.bodynet` P30, loads once at start; the error leaves the game without a network |

The bridge itself is reconnected once in 0,5–3 s If the connection to the server is broken, all NPC under control return to routine.

`body_watch` — separate subscription without body capture: native AI continues to work. It is reset during reconnect, loading and unloading the world;  `hello` or `world_loaded` must be re-required. The NPC symbol must clearly indicate one actor: copies of one script instance are not selected by the API. Without body lease in the numerical stream `can_decide`, `control_allowed` and `action_mask_valid` are equal `false`. `native_decision_eligible`  `availability_mask` is the observed feature. With v41 after `body_acquire`, the general referee publishes a separate authoritative `action_mask` and current control/goal versions. With v45, a conventional bridge accepts a change of list when the body is occupied if all NPC under lease or with `acquire_pending` remain on the list and the frequency does not change. Their identity, lease, claims and sequence of observations are retained. Only free ones can be removed NPC; the empty list of owners is rejected. Disconnect/reconnect gives native the current continuous segment before resetting IDs.

A message from a conventional bridge has a shell `{"type":"body_observations","packet":…}`.  `packet` has the same pattern return headless API: `kind:"body_observations"`, `schema_version:1`, generation and `observations[]`. Native queue of a conventional bridge stores up to 16 lines. Primary socket buffer from 64 KiB the flow of this stream is waiting, and the displacement is reflected in the `dropped_total` / `dropped_since_drain`. `GameLink.body_latest` the last watch is up to four actors, `pop_body_observations()` reads a four-pack queue; `body_buffer_dropped_packets` considers overflow of this queue, `body_sequence_gaps` - undelivered observation numbers. Older generation and repeat sequence do not update state or re-invoke listener.

`packet.generation`  `world_epoch` stands for the age of observation: it also changes with a new subscription without body owners, so it is not equal to the meter reset headless runner. When changing the list of conventional bridges under lease or with `acquire_pending`, the era is preserved. `motion_discontinuity` mark break-up;  `null` and `velocity_valid=false` are the same speed, although `dt_game_ms` remains the actual speed. `self.skill_talent`  `skill_valid` indicates which native weapon talent corresponds to `skill` and whether this feature is available.

## Game → server

In v69 a seamless crossing sends a hero snapshot with `region_changed: true`.
Update the active world from `world.name` and refresh the player without
advancing the session generation, clearing the roster or caching the hero as an NPC.
Ordinary snapshots omit this field. In a paired session the AI bridge uses
shared coordinates (Khorinis origin, centimetres) for snapshots, routines,
waypoints, chests, noise and position commands regardless of the starting region.
Single maps keep their own coordinates. Use a matching v69 server for paired play.

| `type` | Fields | When |
|---|---|---|
| `hello` | `protocol`, `client`, `codepage`, `body_net` (v54), `game_id`, `ai_pack`, `ai_overlays` (v68) | immediately |
| `session` | `branch`, `parent?`, `parent_seq?`, `reason` | game branch (see "Sessions and"Memory:)After `hello` (`reason:"connect"`), after a new game (`new_game`) and upload save (`load`), before `world_loaded` |
| `world_loaded` | `world` | after connecting, loading and changing the location |
| `loading` | — | before loading or changing location. All right NPC they've been released by now |
| `hero_deed` | `id`, `kind`, owner, victim, place, time, `witnesses[]` | (v42) statuary; the decision on the crime is made by the server ([below](#hero-affairs-v42)) |
| `npc_deed` | field `hero_deed`, `culprit`, `culprit_guild`, `culprit_npctype` | (v47)  NPC case initiated by the server with `deed:true`; theft on transfer, assault on first damage ([below](#things-npc-v47)) |
| `saved` | `branch`, `seq` | playback; c Preservation of the memory position `seq`. When NPC is saved, it is not released |
| `chronicle_get` | `req` | (v55) chronicle;  `chronicle` answer with the same `req` |
| `fate_end` | `req`, `kind`, `killer`, `name` | (v56) end of the game: `death`, `wrath` or `finale`;  `fate_card` answer with the same `req` |
| `result` | `req`, `ok`, `error?`, `value?` |  `attach` / `detach` / `debug` / `graph_patch` and body commands; `value` — debugging commands about dialogue (v8) and typed receipt/status/events combat API (v41). `accepted` non- `started` |
| `attached` | `npc`, `name` | NPC managed |
| `detached` | `npc`, `reason` | NPC let go |
| `snapshot` | `region_changed?`, `t`, `world{name,day,hour,minute}`, `npc{…}`, `player{…}?`, `nearby_waypoints[]` | for NPC under control – once in 500 ms, after each action and on request;  v7 on demand and free NPC, one-time |
| `body_observations` | schema version, generation, limited numerical observation package and pass counters | only `body_watch`; 10 or 20 Hz on NPC, after world/player/animation updates. A conventional bridge sends a finished package to the next one `onTick` |
| `body_control_events` | process/world epoch, `events[]`, `dropped_total` | limited lifecycle/ownership flow from the total encoder; it is sent with an active subscription. Beginning/Completion is related to command and execution IDs |
| `body_policy` | identity lease, counters of decisions and failures, actions and resets of memory, p50/p99 step in μx | (v54) once per second on NPC with `policy:"engine"` and immediately upon request release; [contract](#the-politics-of-fighting-in-the-engine-v54) |
| `action_result` | `id`, `npc`, `status`, `detail?`, `distance?` | action ended |
| `perception` | `npc`, `perc`, `other`, `distance`, `victim?` | perception of NPC under control, no more than 1 once per second per pair (`perc`, `other`) |
| `pong` | `req` | reply `ping` |
| `player_text` | `text`, `focus?` | the player typed a string and pressed Enter (v7: short T input string, no addressee). `focus` — NPC, rust stare. Who's told, the server decides |
| `line_started` | `npc`, `line`, `voiced` | NPC he began to say the sentence he had sent `say`. `voiced` — voiced |
| `svm_line` | `id`, `npc`, `svm`, `text`, `target?`, `overlay` | (v50) human NPC begins native SVM line in the world in replacement mode; the hero and the lines in the dialogue window are excluded; name SVM with `$`, native text in UTF-8, addressee if available, sign of a line on the move |
| `combat_hit` | `npc`, `by`, `damage`, `hp`, `hp_max`, `down`, `dead`, `kind` | (v51) actual health loss in close combat, from an arrow or spell, after handling damage |
| `ptt_start` | `focus?`, `audio?` |  T, anywhere (v7): it's time for the server to write the microphone. `focus` — NPC, rust stare. `audio` — test test bench speaks for hero: the path to WAV (16 bit, mono) on the server machine instead of the microphone; the server only takes it from `--voice-files` |
| `ptt_stop` | `focus?` | T holding longer 300 ms and releasing: recognize what was said. `focus` — leave-of-war |
| `ptt_cancel` | `focus?` | T it was a short press (opened the input line), the record was thrown away |
| `follow_ended` | `npc`, `reason` | NPC stopped. `stopped` / `replaced` — team-wise. `target_gone` / `target_too_far` (> 60) `timeout` (only if it is given in `follow`); then let go NPC (`detached`, `reason:"follow_ended"`) |

**Fields `snapshot`:**
- `npc`: `id`, `name`, `pos[3]`, `rot`, `hp`, `hp_max`, `busy`, `action?`, `following`, `gaze?` (v27), `waypoint?`, `nearest_waypoint?`, `inventory[]` (`item`, `name`, `count`, `value` — price per piece in gold (v67), `equipped`, `mission` — v39, only for the subject of the mission `ITEM_MISSION`; no more than 40 of objects);
- `player`: `name`, `pos[3]`, `ahead[2]?`  `right[2]?` (v32: where it looks, `x` and `z`, and to the right of it as on the screen), `distance`, `guild`, `hp`, `hp_max`, `armor?`, `melee?`, `ranged?`;
- `nearby_waypoints[]`: up to 6 vapoints within a radius of 20 m;
- `nearby_npcs[]`: up to 8 NPC in radius 15 m (`id`, `name`, `distance`, `guild`, `dead`), without NPC and player.

**Causes `detached.reason`:**
- `server`, `console` — released by command of the server or from the console;
- `routine` — action `return_to_routine`;
- `loading` — before loading or changing location;
- `server_disconnected` — communication with the server is cut off;
- `down` — NPC killed or unconscious, the routine is not restored, scripts continue to work;
- `lost` — NPC vanished.

**Statuses `action_result.status`:**
- `done` — action accomplished;
- `failed` — NPC it stopped where it needed to or the target was gone;
- `timeout` — expiration date, NPC action line cleared;
- `cancelled` — replaced by a new action or NPC released;
- `rejected` — faulty arguments or NPC not under control.

## Server → game

| `type` | Fields |
|---|---|
| `chronicle` | `req`, `fate[]`, `others[]` — (v55) [chronicle](#chronicle-data-v55) |
| `fate_card` | `req`, `off`, `title`, `text`, `feats[]`, `chapter`, `day`, `count` — (v56) [score-card](#final-map-v56) |
| `attach` | `req`, `npc` |
| `detach` | `req`, `npc` |
| `svm_mode` | `replace`: bool — (v50) replace SVM eventuality `svm_line`; default `false` |
| `action` | `id`, `npc`, `action`, `args{}` |
| `snapshot` | `npc`: request a picture now |
| `player_pose` | `req`, `pose`: `kneel` or `none` (v52); hero's native pose, the answer `result` |
| `body_watch` | `req`, `npcs[]` (4 of the explicit characters NPC), `rate_hz` (10 or 20, by default 20). Answer `result`. S v45 the list can grow and shrink at the same frequency, keeping all the NPC bottom lease or `acquire_pending`; fail. Without owners, an empty list turns off subscriptions, any reconfiguration completely resets observations. Unknown, repetitive and ambiguous symbols are rejected |
| `body_acquire` | `req`, `entity_id`, `session_epoch`, `world_epoch`, `provider`, `target_entity_id`, `body_control:true`, `mode:"realtime"`, `timeout_ms`, optional `policy:"engine"` (v54) |
| `body_action` | `req`, full-fledged lease identity, `goal_version`, `target_entity_id`, `observation_seq`, `issued_game_ms`, `command_id`, `action_id` (0–11), `ttl_ms` (1–1000); [dictionary](npc-body-api.md) |
| `body_goal` | `req`, lease identity, increasing `goal_version`, current native `target_entity_id`; after the update, you need fresh sample |
| `body_heartbeat` / `body_release` / `body_disconnect` | `req`, lease identity: actor/process/world/control generation/provider. External disconnect also scoped; loss of socket itself invalidates all of it leases |
| `body_control_status` / `body_events` | `req`; status  drain of the total limited event buffer in `result.value` |
| `ping` | `req` |
| `say` | `npc`, `line`, `text`, `audio?`, `words?`, `stream?`, `rate?`, `mood?`, `to?`, `cues?`, `leak?` |  NPC (line usually one sentence). `line` — unique id with prefix `AIB_`. Audibly – in two ways: `audio` — WAV file in base64 (16 bit, mono), the line lasts as long as the audio sounds; `stream: true` — the voice comes after the `say_audio` (PCM 16 bit, mono bit  `rate` frequency) and ends with `say_end` With v6 can speak and free NPC (not under control not in dialogue:)the line gets in its turn AI and waits for what it is doing for (example, while he is walking, the queue does not understand). `overlay:true` (v6) — say on the move: past the queue, NPC does not stop (runs, fights); the game does not organize such lines, the server sends the next one when the previous one was played. With v8 `line`, there can be a id original line (`DIA_XARDAS_TODO_14_01`): the subtitle and voice are taken from the game files `text` is not needed `line_started` comes with `voiced:true` `mood` (v9) – the face of NPC, while he's saying a line more 2 then, (after a while, the)hands are (turned on and on often) and the voice of TTS: `neutral`, `friendly`, `angry`, `hostile`, `afraid`, `pain` (Game Heads Faces `S_NEUTRAL`, `S_FRIENDLY`, `S_ANGRY`, `S_HOSTILE`, `S_FRIGHTENED`, `T_HURT`); without `mood`, the face does not change. `filler: true` (v14) — the first reaction to the phrase of the hero ("Hmm...", "What?!", "Uhhhh!"), said immediately, while the model thinks about the answer: NPC continues to think after it, the look returns only with the first line of the answer; `mood` she has a tone of reaction (in discontent `angry`). `to` (v15) — to whom it says NPC. The speaker first turns to him with his whole body, then speaks; while the line sounds (and the second after), both look at each other, and the addressee listens like a listener of the hero. Subtitle — "Name -> Name of addressee". The line on the move (`overlay`) does not turn, only the look. `PLAYER` or without `to`, the hero. If the addressee is not, he is dead, unconscious or in dialogue, the line does not sound. The queue of two NPC bridge does not lead: the next line server sends when the previous sounded |
| `say_audio` | `npc`, `line`, `data`, `words?` | another piece of streaming voice, base64 |
| `chat_text` | `npc`, `reply`, `text`, `final` |  NPC response as it is generated: `text` is all text at the moment. Subtitles show it with one record that grows. Lines of this answer (`say` with the same `reply`) voice and animate it, the text is not re-output, but only prolong the display |
| `say_end` | `npc`, `line`, `audio_s?`, `error?` | the voice of the line came in full (`audio_s` seconds) or broke off (`error`) |
| `say_face` | `npc`, `line`, `fps`, `shapes`, `data`, `emotion?` | v63: the face of `line` by its sound; after `say`, before the first `say_audio`. [Detailed](#face-by-sound-v63) |
| `chat_status` | `npc?`, `status`, `detail?` | the state line under the subtitles: `thinking` ("Xardas thinks..." `npc` - who) `recognizing` / `idle` / `error` (with `detail`) / `notice` (`detail` as is) |
| `transcript` | `text`, `final`, `to?`, `to_name?` | what the player says. `final:false` — text recognized on the fly while the key is clamped: the game shows it in the recording string. `final:true` — the result, for voice and for the typed line: subtitle "You -> `to_name`: …" (v7: who is told, the server decided; without `to`, in the air).  NPC server is running itself |
| `hush` | `npc`, `reply?`, `said?`, `line?` | NPC interrupted (v7): his voice is silent immediately, the lines that have not yet begun do not sound, the AI queue goes on.  `reply` 's response subtitles leave only what is said (`said`) and goes out. `line` (v15) — the same is true for a non-answer line (without `reply`): its subtitle leaves `said` and goes out, and the NPC to which it is said (`say.to`) ceases to listen |
| `memory` | `branch`, `seq` | branch-memory position after each record; the game writes it to the next save |
| `debug` | `req`, `cmd`, team-argument |  `-devmode` only, for autotests. Answer — `result`.  `save` / `load` (`slot`) – Save or Download `save_slot_<slot>.sav`; `spawn` (`instance`, `near`=hero `distance`=600) - to create a creature, for example `WOLF`on `distance` before NPC (v6); `player_weapon` (`state`: `melee` / `none`) — heroes take out or remove weapons (v6); `player_goto` (`waypoint`, or `near` + `distance`=1500 - The nearest vapoint is not  `distance` cm from NPC) - the hero is transferred there (v7); `ptt` (`state`: `start` / `stop` / `cancel`) —  T key as the player presses it, with its focus (v7); `type` (`text`) — typed line-off (v7); about dialogue (v8, see "Plot Graph"): `dialogs`, `choose`, `eval`, `check`; for the director (v8): `kill` (`npc`) — NPC dying, undead; `kill` (`npc`=`PLAYER`, `by`) — the hero dies, his killer is `by` if given (v56, final map); `kill` (`instance`, `near`=hero `by`=hero) - closest to `near` A living creature of this species dies by hand `by` (hero or NPC) in close combat right in front of him, and the NPC around him and the killer himself perceive it as a fatal blow; `teleport` (`near`, `distance`=600) — hero stands on the ground in `distance` cm in front of NPC facing him; `skip_important` (`near`) —  NPC ’s important dialogues are considered to be told, and it doesn’t stop the character from talking; `player_goto`  `to` is the closest to NPC `to` vapour `distance`=300 cm; `time` (`hour`, `minute`) — the day before the day before the day before the day before like (a dream); `player_equip` (`item`) — the hero receives an object and puts it on, for example, someone else's armor (v11); `waypoints` — all parts of the world `value` [{name, x, y, z, fp, roof, room?, conn?}], for the directory of places (v11; v32: `roof`, `room`, `conn`, [below](#place-map-v32)); `npc_goto` (`npc`; `waypoint`, or `to` + `distance`=300 - so much in front NPC `to`; `face` — NPC, which one to turn to?) - NPC gets there on the ground (v15). He does not freeze and does not take control: the lesson continues, and the routine can take him back (keep him in place — `npc_act start_activity`); the turn is held until it is replaced by a cycle of state. Refusal – NPC is no, he is a hero, dead, unconscious, in dialogue or under the influence of the `attach` |

For battle test bench (v43): `debug npc_hit` (`npc` - victim `by` – NPC striker) sets one confirmed nude contact weapon within 5 m. Debugging misses only block and rebound; calculation of damage, armor, reactions, perceptions and hit history remain regular. Both NPC they must be alive, the victim vulnerable. Answer: `attacker`, `victim`, `game_ms`, `hp_before`, `hp_after`; no loss of HP – denial. `fight_reactions_bandits` opens the previous response window in 3000 ms for this hit, checking the attacker's and victim's native events and change HP.

**`attach`**  NPC is not found in the current world, is a player, or NPC is unconscious or in dialogue. While NPC is in control:
- its schedule and script perceptions on pause (perceptions leave the server with events `perception`);
- normal dialogues with him are not open.

### The politics of fighting in the engine (v54)

`hello.body_net` look `{"loaded":true,"checkpoint_sha256":"…","error":null}`.
When a download error `loaded:false`, `checkpoint_sha256:null`, `error` contains a cause;
the game continues to work without the network. `.bodynet` it is loaded once at the start of the
`JIVAT_BODY_NET`, variable-free from the home catalog
`.local/share/gothic-ai/body/nets/p30.bodynet`.

Optional `policy:"engine"` in `body_acquire` entrusts the choice of primitives to the engine.
Without a loaded network, the request is rejected from `body_net_unavailable`; other,
identity, expectation of the boundary and return of native remain the normal conditions lease.
Without `policy`, the external path remains `body_action`. Server and Launcher This Mode
until they choose. The server owner still supports lease via the
`body_heartbeat`; local policy does not replace the owner's watchdog.

The engine transmits each new lease periodic string to the `BodyPolicyRuntime`
in the same JSON as published in `body_observations`. Weights shared, memory GRU for each
lease own. Lines older than the action taken or the permissible age are processed
only in memory, according to the rules `BodyFight._row`. `observation_too_old` repeat:
after `hidden_reset` before the next line is reset runtime; tenth
successive temporary refusal ends the battle. The remaining policy failures are completed
straight away. The procedure is routinely checked and `FightAlgo::resolve`, `ttl_ms:100`
 `t_game_ms` line. After safe transfer, the control is returned native:
ownership-event `reason:"native_restored"`, `release_reason:"policy_fallback:<reason>"`.
Observations for this NPC continue as before.

`body_policy` — A separate message of the game, not an element `body_control_events`:

```json
{"type":"body_policy","session_epoch":1,"world_epoch":2,"entity_id":3,"control_generation":4,"goal_version":1,"target_entity_id":5,"t_game_ms":1000,"t_wall_ms":1200,"decisions":18,"fallbacks":{},"steps":20,"p50_us":240.0,"p99_us":320.0,"final":false,"reason":""}
```

It is sent once per second wall time for each lease time `policy:"engine"`.
`decisions` (applied solutions), `fallbacks` (dictionary cause → number), `steps`
(number of measured steps) and p50/p99 are related to the past interval.
Optional `selected_actions` and `accepted_actions` fields – action name dictionaries →
number same-size. The names and order are the same as `actions` in `.bodynet`:
`continue`, `approach`, `turn_to_target`, `strafe_left`, `strafe_right`, `jump_back`,
`attack_front`, `attack_left`, `attack_right`, `block`, `wait_200`, `wait_300`.
`selected_actions` considers network solutions prior to attempted application, including rejected;
`accepted_actions` — only those successfully adopted by the engine, their sum is equal to `decisions`.
Optional `hidden_reset` Integer Considers runtime Memory Resets Over an Interval,
including the creation of new lease memory and resetting when `observation_too_old`.
All counters will be reset after sending. Without these fields, the server receives `{}`, `{}`, and `0`;
old servers ignore unknown fields. This is a compatible v54 addition, number
protocol does not change. `BodyFight` summation `FightSummary`; line-form
`neural-body end …` persistence.
Opt-outs include policy rejection and application of the selected action.
Step time is measured in microseconds; in the absence of steps, both percentiles are equal 0.
When release is requested, the last interval is sent immediately to `final:true` and
the cause of release in `reason`, including the usual termination and watchdog.
At the end of the refusal fight:
runtime fallback  `reason:"policy_fallback:<reason>"` gives, policy error —
`policy_error`, final refusal — `body_action_rejected`.
Refusal to apply `stale_observation`, `expired`, `expired_wall`, `command_busy`,
`target_invalid`, `masked`, `locked` allow up to ten consecutive attempts
new lines, like in a server pilot.
Periodic communication shall have `final:false`, `reason:""`.

### Action

Each NPC performs one action at a time, the new one supersedes the current one. `args.timeout_ms` redefining the default period.

Actions are in NPC ’s queue after the already sent lines: he first talks, then acts. The term of validity begins to be counted when NPC has agreed. Repression and `stop` do not erase unspoken lines.

| `action` | `args` | Term | Success |
|---|---|---|---|
| `go_to_waypoint` | `waypoint`, `radius`=300;  `pos[3]` and `points[]` are not required to go to the nearest point to `pos` from `points` (place from the place book; without `points` – to the nearest bridge at)all, `waypoint` – spare for the old bridge; `pace` (v38): `run`, `walk`  `hero` – The hero’s pace all the (way runs while he runs, walks and sneaks with him; conductor ahead of it,)without `pace` - what NPC was | 60 s | NPC within `radius` of the point |
| `go_to_npc` | `npc`, `radius`=400, `close`=false (v52) | 60 s | NPC within `radius` of the target; early stop of busy queue requires a free beam. Only `close:true` transmits the radius to the native approach and requires a beam at the final `done` |
| `turn_to` | `npc` | 5 s | line worked out |
| `play_ani` | `name`, `hold_ms`=0 (0–60000, v52) | 15 s + `hold_ms` | at zero, animation played out; otherwise held `hold_ms` from the actual beginning, interrupt → `failed`, unknown → `rejected` |
| `wait` | `ms` (≤ 60000) | `ms`+2 s | — |
| `stop` | — | — |  `done`: Remove the queue and clear the queue if NPC doesn't speak |
| `follow` | `npc`=`PLAYER`, `timeout_ms`=0 (timeless; to v22 — 10 min) | — | immediately `done`;  NPC is kept within 4 m of the target and keeps its step: runs, walks or steals as it is; more than a 8 m, he is running |
| `give_item` | `item` (symbol), `count`=1, `npc`=`PLAYER` | 30 s | NPC approach (if further than 3,5 m), rotate and transfer the object from your inventory; the player sees "the item received" |
| `take_item` (v22) | `item` (symbol) | 30 s | NPC it approaches the nearest such object on earth (in 20 m) and raises it like script `AI_GotoItem` and `AI_TakeItem`; `done`, when he has the item in his inventory. There's no one around — `rejected` |
| `debug_add_item` | `item`, `count` | — |  `-devmode` only: Puts the item in the NPC (inventory for tests) |
| `return_to_routine` | — | — | immediately `done`then `detached{reason:"routine"}` |
| `fight` (v6) | `npc` | 60 s | native battle of the game (`ZS_ATTACK`) with the goal: during the battle, the bridge gives NPC scripts, when the state is over - takes back the (weapon is removed). `done`  `detail:"target is down"` if the target is defeated |
| `flee` (v6) | `npc` | 20 s | native flight (`ZS_FLEE`) from the target, also through scripts. Short retreat — `timeout_ms`=3000 |
| `draw_weapon` (v6) | `kind`: `melee` / `ranged` (by default, what is) | 5 s | weaponize |
| `remove_weapon` (v6) | — | 5 s | put down |
| `say_svm` (v6) | `svm` (for example `NOTNOW`), `npc`=`PLAYER`, `overlay`=false | 10 s | voice-over; `overlay` — on the move, without turning or stopping |

Monsters have `npc` targets that are common to the entire species (`WOLF`): the bridge takes the nearest living object (v6).

`go_to_npc` it starts straight if `canSeeNpc(target, true)` gives a free beam. Otherwise, chooses the nearest point to the target network, visible from it (if not, just the nearest), goes through the network and then directly to the network NPC. If the queue is busy, NPC does not speak, and beyond 2 with moved less than to 75 cm, the bridge clears the queue and re-builds the path from the current location, including inside `radius` until the target is visible. Direct course during rescheduling is selected in free beam or as a last chance, when the repeated route over the network ran closer to 1 m to the place of the previous rescheduling. The stop timer is run from the first horizontal step or through 3 from the start of the action, if the step has not yet been taken: the initial subject animation and rotation are not considered to be the stop; timer suspended during line. Without `close:true`, the native approach remains `GT_Way` with the previous combat threshold; when the queue is empty, the distance ≤ `radius` gives `done` regardless of visibility as before. Only a short approach to the humiliation scene sends `close:true`: it transmits `radius` to the native queue (`GT_Point`) and requires a free beam to stop and finish `done`. The other `go_to_npc` calls do not send the flag. Start of the route, move once in 5 s, replanning and the result with distance and time are written in `game.log`. The default bridge term is 60 s; `vanilla._go`  `check_walk` transmits `timeout_ms=120000` and waits for a response to 130 s. The form of the message and the version of the protocol are not changed.

### Toast of achievement (v53)

The server sends `feat_toast{feat, title, text, icon?}` when the hero recorded the achievement ([achievements.md](achievements.md)). No answer. `feat` — id  `title` and `text` – name and string in UTF-8, `icon` – the path to png/jpg, which reads the game (empty – no picture).

The game shows a toast in the upper left corner, on the parchment of the game's letters: on the left, the picture 96 px (with the interface scale), on the right, the name in the font of the book and the line below it. Toast manifests itself for 0,3 s, holds 3,5 s and still 35 ms per line letter (no longer than 7 s), fades for 0,7 s. No sound. A few toasts take turns; no more than four are waiting in line, the old ones fall out. While the scene hides the chat (necromancer's answer), the toast is not visible either.

### Chronicle data (v55)

The game sends `chronicle_get{req}`, where `req` is a unique query string. The server always answers `chronicle{req, fate, others}` with the same `req`: reads facts, without reference to the model. Without achievements, before the session and at `--no-feats`, both lists are empty.

Isa SQLite partial-index `events_by_feat` chosen only `feat`, `feat_epilogue`, `feat_epilogue_shown` and `fate_end`; the chapter and day of the fork read separately from the latest facts of the general part. When the existing database is opened, the previous index, which does not yet include `fate_end`, is recreated with a new definition; current index is maintained. The usual facts of copied branches are not scanned for this sample and are not re-examined in Python, copies of the achievements of the current fate are not prepared for the conclusion of the new sample.  200 ms limit checks `test_fates.py` on 3000 facts and chain of 30 downloads with 200 new facts in each branch.

`fate` — reaching the current branch in order of recording. `others` —  `{chapter, day, feats, ends}` fork from late to early; `feats` — achievements in order of record that are not in the current branch. Copies of one `id` in daughter branches are shown once. Only branches of the same passage one root of (the tree are counted); the fork is determined by a common ancestor and `parent_seq`, its chapter and day are taken from the common part before the divergence. Forks without `feats` are not passed even if there is an end game in the wickets.

Each entry in `fate` and `others[].feats` contains:

| Field | Value |
|---|---|
| `id` | id factualization `feat` |
| `title`, `text`, `category` | title, text and category |
| `chapter`, `day` | chapter and game day of achievement, whole numbers |
| `engraving`, `icon` | absolute paths to `engraving.jpg` and `icon.png`: the reach file, otherwise the file of its category from `assets/feats/categories/<category>/` |
| `epilogue` | epilogue text, only if there is a branch in it `feat_epilogue_shown` |

An empty string means "no: a"missing file gives an empty path, an missing or not yet shown epilogue gives an empty path `epilogue`. Unseen epilogues are not transmitted. Both JSON texts and paths are available in the game UTF-8.

With v57, the fork has `ends` – a list of the ends of other destinies; it's empty by default. The end of the `fate_end` fact is included in the same fork ( `(common, cutoff)` key) as the achievements of its branch only if at least one of its achievements, including an inherited copy, has entered the `feats` of this fork: it is not in the current branch. Death without such achievements is not transmitted. The end of the current branch does not fall into `fate` or into the `others`.

Each `ends` entry contains a fact field `fate_end`:

| Field | Value |
|---|---|
| `kind` | `death`, `wrath` or `finale` |
| `title`, `text` | name of fate and final line |
| `name` | the name of the killer may be empty |
| `chapter`, `day` | chapter and game day of the end of the game, integers |

The end is the time of the record of fact. The same fact with the same `created` and content in multiple copy branches gives one end. The bridge retains UTF-8 field-wise `title`, `text` and `name`. In the absence of `ends`, the list is empty.

Page calls `AiBridge::requestChronicle(callback)` from main stream. Coincidence `req` response causes callback in main stream of game;  callback immediately receives empty data. Data is collected by `fates.py`, the console command of the `fates` server prints fate and forks with names and open epilogues, and under the fork - the view of the end, the name of fate and the final line. The rendering of the page is not included in this contract.

### Final map (v56)

The game sends `fate_end{req, kind, killer, name}` at either end of the game: `death` - the death of the hero, `wrath` - the end of Xardas' anger, `finale` - the final game. `killer` — the killer's instance, `name`, is his displayed name in the UTF-8; both lines can be empty. The server responds to each request with one `fate_card` with the same `req`, including an error.

| Field of response | Value |
|---|---|
| `off` | `false` default; `true`  `--no-feats` or `serve --no-fate-card`, without model or fact |
| `title`, `text` | fate name up to four words and one or two sentences before 220 characters about the entire passage |
| `feats` | up to three `ChronicleFeat` records of the same form as in v55, in chronicle order; epilogues - only shown by the hero |
| `chapter`, `day` | play-off |
| `count` | totality of current destiny |

The writer uses a model showrunner and `CACHE_KEY = "chronicler"`.  `write_fate{title, text, best}` Tool Selects Up to Three `id` Achievements of Current Branch. Entrance: View of the end, killer name, titles and lines of achievements with revealed epilogues, chapter and day, last 40 facts in the form of a hero (`hero_view`). The hidden truth of the model is not transmitted. Validator checks lengths, belonging to `best` branch, other people's names, first and second person. One repeat gets mistakes; both attempts are limited to 20 s

Without a model, with an error, timeout or two deviations `best` - the last three achievements of the branch, and the text is fixed:

| `kind` | `title` | `text` |
|---|---|---|
| `death` | End of road | Here the hero's path is cut short. |
| `wrath` | Perpetual service | Xardas did not tolerate insolence, and the hero became his servant. |
| `finale` | The path is passed | The hero defeated evil and left these lands. |

The result is recorded by the fact `fate_end`: `kind`, `killer`, `name`, `title`, `text`, `best`, `chapter`, `day`, `fallback` (boole). Repeat in the same branch reads this fact without a model; loading an early save creates a branch without the previous result. `collect_fates` it does not show the end of other lives.

`AiBridge::requestFateCard(kind, killer, name, callback)` name-to-name UTF-8. `parseFateCard` stores names, answer lines, and image paths in the same encoding. Coinciding `req` causes callback in the main stream, as in the `requestChronicle`; without communication callback immediately receives `FateCard{off=true}`, when the breakup – all waiting. Painting a map `ai_bridge/fateend.*` ([achievements.md](achievements.md#how-it-works-now)); `fate_end` the game sends through 4 with the hero's death, the rage card key and instead of the `exitsession` finale.

### Hero pose (v52)

The server sends `player_pose{req, pose:"kneel"|"none"}`, the game responds `result`. Team's working without a team `-devmode`. `kneel` he removes his weapon and launches his native `T_STAND_2_PRAY` → `S_PRAY`; the hero remains in the cycle after the scene ends. Motion, rotation, attack, conversation or `none` trigger `T_PRAY_2_STAND` found in `HUMANS.MSB` archive `Anims.vdf` (compiled `HumanS.mds`). During the transition, traffic control is waiting for it to end. Breaking the bond takes off the pose; new posture state is not recorded in the save format.

 `snapshot.npc.animations` and `snapshot.player.animations` – names of current native animations; `snapshot.player.kneeling` shows hold of posture. `npc_view.senses_range` — native radius of perception NPC in centimeters. These fields allow you to check the scene for state and give memory to witnesses in their own radius.

## Combat events (v51)

`combat_hit` is sent from `Npc::takeDamage` after a change in health and treatment of fall/death, only if the actual loss of health is greater than zero. `npc` — the symbol of the percussion, `by` - the hit (`PLAYER` for the hero), `damage` - the lost HP, `hp` and `hp_max` – health after impact, `down` and `dead` – final state; `kind` — `melee`, `ranged` or `spell`. The event comes if at least one participant is a non-hero person (`guild < GIL_SEPERATOR_HUM`) within the event radius 30 m from the hero, including when the hero is hit and the hero is hit. There are no events in the dialogue window. The engine does not limit the frequency and does not add a native line for this event.

 `combat_barks` listens to events independently of SVM, selects a speaker and asks only for a fast model. If you do not have Gemma, delay or drop the answer, silence remains. Voice and subtitles are standard `say` with `overlay:true`; frequency restrictions and conditions are described in [battle-fight](npc-agent-combat.md#remarks-in-battle).

## Native cues SVM (v50)

After `hello`, the server sends `{"type":"svm_mode","replace":true}` only if the `DialogueManager` has a fast model (`quick` is not `None`), it is not disabled after errors and is not specified `--no-svm-lines`. Otherwise, it's a flick `replace:false`. Three consecutive model errors are returned `replace:false`; lateness is not considered an error. Trial query once in 30 c checks for recovery and returns `replace:true`. The command can be repeated at any time. Before the first command and without communication with the server sound native lines.

In the SVM replacement mode of the human NPC (`guild < GIL_SEPERATOR_HUM`, not `npc.isPlayer()`) in the world, the engine suppresses native sound and native subtitles and sends `svm_line`:  `id`, a unique symbol of `npc`, the name `svm` (e.g. `$KILLENEMY`), native text `text`, the symbol of the addressee `target` if available and `overlay` for the line on the go. This is the `GameScript::aiOutputSvm` path for `AI_OutputSVM`, `AI_OutputSVM_Overlay`, `B_Say…` and SVM, bridge and the combat shout straight bridge. Hero never intercepted: his native SVM sound and do not generate `svm_line`. In the (`DialogMenu::Pipe::outputSvm` / `outputOv`) SVM dialog `svm_line`. Beasts and monsters keep their behaviors.

The AI queue waits for the same duration as in the native line, and ends it as said: the warning and the next action of the script do not accelerate. There is no separate response to the event. The server requests Gemma for native meaning and environment and speaks conventional `say` / `say_audio` on the go, keeping the addressee `target`. The first phrase should be ready for 2,0 from the reception and contain no more than 12 words; delay and lack of response do not return the native line. Occupancy restrictions, distance and repetitions, NPC history and track are described in the following paragraphs [current conduct of the agent](npc-agent.md#how-it-works-now).

## Cooperative speech (v70)

One game host connects to `/coop` for one live session. It sends `hello` with
`client="coop"`, protocol 70, UTF-8 and the game's world pack. An invalid
handshake closes this socket without replacing the interactive session.

* On this connection a `mod_catalog` with only `facts` replaces the previous
  snapshot before a turn. An empty list clears it. The package uses existing
  [Mod Kit fields](#modkit-v66) for [participant observations](architecture.md#what-an-npc-knows-about-a-participant).
* `npc_turn` carries a strictly increasing positive uint32 `turn` per socket,
  a positive uint32 `participant`, decimal strings `speaker` and `addressee`
  for distinct nonzero uint64 entity IDs, the persona symbol `npc`, display
  `name` (up to 256 UTF-8 bytes each), and `witnesses` (up to 64 distinct
  other participant IDs). Supply either `text` (1–2048 UTF-8 bytes) or
  `pcm` (base64, mono signed 16-bit little-endian 16 kHz, up to 16 seconds).
* `npc_reply` echoes `turn` with subtitle `text` and optional base64 `wav`
  (up to 768000 decoded bytes). Failure carries empty text and `error`.
  Clients never choose recipients. The game host binds each reply to the
  original input source and resolves its audience at delivery time.

The AI service accepts up to 64 concurrent requests per connection. Duplicate
or older turns are ignored. The service times out after 29 seconds. The host
discards outstanding replies after 30 seconds or on disconnect. See the
[host contract](architecture.md#npc-conversation-turns).

## Conversation and lines (v7)

No Chat Window: Conversation - World Events see also (WEB. [npc-agent.md](npc-agent.md#live-conversation-m5e)).

- **keyboard T.** Holding anywhere - voice (see below). A short tap opens the input bar at the bottom of the screen: Enter sends, Esc closes. The keyboard is occupied only while the line is open; the rest of the time, all the keys except T go into play - the hero runs and fights while he talks.
- **Who's told, the server decides.** The game sends a phrase with the hero's focus (`focus`), the server selects the addressee and answers the final `transcript` with `to_name`: the phrase is visible with the subtitle "You -> Xardas: …". NPC no one is grabbing: if the server needs a NPC body (listen on the spot, give the object away, follow it), it takes it to a normal `attach` and releases it `detach`.
- **Remarks NPC (`say`).**
  - The usual line goes through the action of `AI_Output`: lip animation, gestures, turn. Line on the move (`overlay`) goes past the queue.
  - Lips move at the volume of the voice (`LipSync` in the engine), without voice – in a circle, as in the original.
  - Face (`mood`, v9) is turned on when the line begins. The mood is chosen by the conversational model: a label at the beginning of the response, for example, `[angry]`, the server cuts it out of the text see the (text. [npc-agent.md](npc-agent.md#face)).
  - The text and duration of the engine takes from the bridge over `Gothic::externalMessageFn`; duration – about 65 ms per symbol, from 1,5 to 12 s
  - When NPC starts a line, it appears in subtitles (the last three records) and the game sends out a line `line_started`.
  - `hush`  NPC interrupts: voice, lines, subtitles.
- **Coding.** The game stores the protocol text in UTF-8 and communicates its internal encoding in the `hello.codepage` (`utf-8` for a new client, `cp1251` for early builds).  WebSocket bytes in both cases contain JSON in the UTF-8.
  - In Russian fonts of the game there are no "glyphs ""for" "e,"-, ","., " No and an indissoluble gap. The bridge changes them to "e", "–", `"`, `...`, `N` and space.
  - The server sends text as is, with an "e": it is needed for voiceover (TTS).

### Face gestures and leaking feelings (v61)

 `say` has two optional fields; without them, the line still works:

- `cues: [{"cue":"doubt","word":2}] | null` — two different gestures, the first in order in the text. Closed dictionary `cue`: `flash`, `doubt`, `smirk`, `press`, `disgust`, `squint`, `frown`, `chin`, `wince`, `glance`, `roll`. `glance` (looking away) and `roll` (rolled eyes) – compatible v61 (2026-11-11) add-on, protocol number unchanged: an engine that doesn’t know them misses an unfamiliar gesture like a gesture that isn’t in a head profile.
- `leak: {"felt":"afraid","half":"upper","word":0} | null` — no more than one break of feeling per line. `felt`: `friendly`, `angry`, `hostile`, `afraid`, `pain`; `half`: `upper` or `lower`. The field only appears when the server has allowed a breakthrough for a known deception.

`word` — word index in `say.text.split()`, starting with 0. The label in the model stream anchors to the first word after it. The finished line is sent immediately, without waiting for the next word. The label after its end refers to the first word of the next line; if there is no word flow before the final reset, the server drops the `debug` tag in the log. Gestures and `[felt:…]` do not cut the line and do not enter into subtitles, voiceover and memory as words. Mood can still divide response to lines. Example: `[neutral] Ну да, [doubt] конечно, ты его не видел.` gives one line `text: "Ну да, конечно, ты его не видел."`, `cues: [{"cue":"doubt","word":2}]`.

The engine plays gestures and breaks through on the speaker's head; how [characterization](own-content-characters.md).

## Voices NPC (TTS)

- The server voices each line through a TTS service ([tts-service/](../tts-service/)) stream. Without a face track, `say` leaves as soon as the first sound appears, followed by chunks of `say_audio`, at the end of the sound `say_end`. With the face track (v63), the line waits for all its sound and track and goes away entirely: `say`, `say_face`, chunks, `say_end` ([Face by sound](#face-by-sound-v63)). Repentances leave strictly in turn.
- The game begins to play the voice with the line, without waiting for the end of the synthesis. The bridge is played by himself (`Tempest::SoundProducer`), from the position of the head of NPC, within the radius of the dialogue. While the length is unknown, the line lasts with a margin (textual evaluation ×1,5). By `say_end`, the bridge shortens it to its present length: synthesis is twice as fast as speech, so the length becomes known long before the end.
- Actions from the same line (`give_item`, etc.) are sent only after the line, so NPC first speaks, then does.
- If TTS is not available or has not been able to reach 8 s, the line goes without sound: subtitles remain.  30 s TTS is not tried.
-  `Gothic::externalSoundFn`: `Resources::loadSoundBuffer("AIB_n.WAV")` asks for bridge before game archives.

## Voice (push-to-talk)

- **keyboard — T**, anywhere (v7). Holding longer than 300 ms writes speech, short press opens the input line. In an open line with empty input, the retention also writes the speech, and a short press prints the letter.
- **The recording is on the server**, the game gets it for the hero's silent track ([v64](#players-live-voice-v64)). `ptt_start` it comes immediately when you press it so you don’t lose the beginning of the phrase; the server at this point interrupts the interlocutor, if he speaks (`hush`). If the key is released before 300 ms, it comes `ptt_cancel`.
- **While the player speaks**, the game itself chooses the listener: NPC in focus, otherwise the last recipient nearby, otherwise the closest person in front of the hero. The listener looks at the hero and nods at `transcript` with `final:false`. Po Po Po `chat_status: thinking` NPC he looks away until he starts to look at (him. [npc-agent.md](npc-agent.md#face)).
- **Recognition** — separate ASR service ([asr-service/](../asr-service/)). Sound goes there in a stream while the key is pinched, and back comes text on the fly (`transcript`, `final:false`). After the release, the server sends `chat_status: recognizing`, then the final `transcript` with the addressee and the NPC response, or `notice` / `error`.
- The server transmits hints to the ASR service - the names of people around the hero with case forms and the words of the world.
- Recording longer than 30 c is terminated (in case the release of the key does not reach the).

### Player's live voice (v64)

 `ptt_audio` with `data` (base64, PCM16 little-endian, mono), `rate` (Hz) `sequence` (the number of the piece from zero for each click), `received_at_us` (Unix-time of receiving the piece by the server, microseconds). Microphone and WAV source are given by 20 ms (`rate // 50` counts; the last piece of WAV may be shorter). WAV it is at real speed, including recording from `ptt_start.audio`  `--voice-files`.

The shipment is independent of ASR while the recording is being made. `ptt_stop`, `ptt_cancel`, `Loading` and the 30 watchman stops sending and drops the queue. By default, enabled; `--no-player-face` turns it off, at the launcher — `voice.player_face = false`.

The bridge only receives sound when the key is pressed. The first piece starts with a silent `LipSync::Track` with a separate name `player-microphone:*`, the rest of the spell it out.  `playedMs` time – minimum length of the written and time from the first piece minus 20 ms. He's ready for it `VISEME` and `SpeechBrows` read `level()` and `tone()` the same way of speaking as NPC; audio device not used. The live input sign only disables the `LipSync` pre-emption on 40 ms at this track, so as not to read the sound that has not yet come;  NPC voices retain their previous preemption. Letting go, canceling, loading and changing the world close the track; new press starts over.

One line of the game log on the statement contains the number of pieces, duration and median /p95 delivery from `received_at_us` to `append`. End-to-end measurement is correct for shared server and game hours (e2e runs them on the same machine). This is a delivery to the track, without microphone capture, 20 ms stock and frame output; the budget to the mouth on the screen is checked by a separate task of the view.

## Sessions and memory

- **Branch** (`branch`) — play-line. A new game and each download starts a new branch with a random id. Changing location and keeping the branch does not change.
- **Memory** NPC stored on the server, by branches: event log with numbers `seq`. After each recording, the server sends `memory{branch, seq}`.
- **Conservation.** The game writes `{branch, seq}` to a separate save record `ai_bridge/session`. The original Jivat does not read such a record and saves it as usual.
- **Downloading.** The game reads the record and starts a new branch with `parent=branch`, `parent_seq=seq`. The server copies the parent’s memory to `seq`: everything that happened after this saving, NPC is forgotten, as well as the game world.
- A non-recorded save (old or made before the bridge) starts a branch with no memory.

## Planner NPC (v5)

Messages for [planner NPC](npc-scheduler.md) oo NPCThose who live according to their own rules not under their (own rules `attach`).
- In the bridge: [Jivat/ai_bridge/npcobserver.cpp](../Jivat/ai_bridge/npcobserver.cpp).
- On the server: `NpcPlanner`.
- Perceptions are visible through a signal `Gothic::onObservedPerception`. The engine continues to process them as usual, the signal only copies the image.

| `type` | Fields | When |
|---|---|---|
| `npc_roster` | `t`, `npcs[]`, `full`=true, `hour?`, `minute?` | time ~0,5 s |
| `npc_event` | `npc`, `kind`, `other`=`PLAYER`, `other_name?`, `distance?`, `detail?`, `victim?` | NPC I didn't see anything under control. `other` — who did it (the symbol of the script or `PLAYER`), `other_name` - His name `distance` from NPC up to `other`.  `noise` (v36) – to the impact site; field and exception [below](#physical-noise-v36) |
| `npc_idle` | `npc`, `act`, `reason`, `detail?` | the soft action (`npc_act`) is over. `reason`: `done` —  `gone` — NPC fell, disappeared or taken under control, `timeout` — 30 s `arrived` (v15) — `start_activity` with `arrive`: NPC has arrived and is busy `failed` (v15) — `give` failed, `detail` – why. The reason to decide what to do next |
| `npc_act_result` | `id`, `npc`, `status`, `detail?`, `action?` |  `npc_act`: `queued` or `rejected` (NPC is busy, dropped, not found).  v36 `action` calls the action; ending cross-reference `npc_idle.act == id` |

**`npc_roster`.** People within a 60 m radius of the hero, monsters are not on the list.
-  NPC: `id`, `name`, `guild`, `distance` (to the hero, see) `in_view`, `activity`, `state` (v7: script state for example `ZS_SIT_BENCH`), `moving` (v7: goes or runs) `heard` (v30How much does the hero's voice go before him, cm; cm. [below](#hearing-the-heros-voice-v30)).
- `in_view` — NPC in the ±60° sector in front of the hero and not further than 30 m.
- `activity`: `routine`, `attached`, `dialog` (the game's native dialogue,) `fight` (weapon in hand), `down`.
- The list is always full (`full`): who is not in it, the planner forgets.

**`npc_event`, significance `kind`.**  NPC is closer to 30 m from the hero, no more than once per second per three (NPC, `kind`, `other`). Events from a hero:

| `kind` | What happened |
|---|---|
| `player_near` | the hero came closer to 5 m. Repeatedly - only if it moved beyond 7 m, and not more often than once in 30 s the. It comes after `npc_roster`, where this NPC is already there |
| `player_speech` | hero Says Something Nearby, `detail` - Text. The bridge does not send the event: the server generates it from the phrases of the hero for NPC closer to 10 m, except for the addressee |
| `enter_room` | entered NPC |
| `item_given` | gave the object, `detail` - name |
| `weapon_drawn` | the weapon has been exposed (with the v6 engine generating this perception as the original) |
| `threatened` | aiming at NPC with a weapon in hand (v6, no more than once in 2 with a gun in hand NPC) |
| `theft` | stealing |
| `attack` |  `detail` - on whom (`you` - on the attack NPC) |
| `magic` | witchcraft |
| `murder` | murder, `detail` - who |

(v6), `other`, or Monster NPC:

| `kind` | What happened |
|---|---|
| `monster_near` | NPC senses of a hostile monster (`ASSESSENEMY`), no more than once in 10 with a monster |
| `monster_attack` | the monster attacks, `detail` - who (`you` - on the very same NPC) |
| `npc_attack` | another NPC hits that one NPC |
| `npc_threat` (v43) | A NPC armed in 12 m is moving towards this NPC: hostile to it or has already designated it as a target of attack, there is direct visibility. Before the first strike; not more than once in a 5 pair.  NPC comes, which the server keeps listening to the hero: before the reaction, the server releases his body |
| `hero_attacked` | someone hitting a hero |
| `monster_killed` | dangerous monster (hostile NPC on the guild table) killed by a man, the danger from him passed. `other` — who killed: `PLAYER`, another NPC, or the NPC; `victim` — monster symbol (`WOLF`), `detail` is his name. A sheep killed by a wolf is not the end of danger: attacking it comes as a threat |

The hero’s blows on a monster are not considered an event: a fight with a wolf is not an attack on someone. Previously, such strikes came as `attack`, and the killed monster – as `murder`, that is, as a crime of the hero.

The server understands `item_dropped`, `player_sits`, `player_sleeps`, but the bridge does not send them yet: there are no perceptions in the engine for them. `item_given` there is nothing to give NPC except trade. Therefore, they do not have their own options in the reaction menu: `pick_up` and `give_back` are removed, the event remains only text in the environment.

Threats and crimes (`weapon_drawn`, `threatened`, `theft`, `attack`, `magic`, `murder` and threats from others) while the game’s scripts are reacting. The planner stores them only as a context for the following decisions; they're moving to a fast model M5c.

**Server → game: `npc_act`** (`id`, `npc`, `action`, `args{}`) — soft-action.
- Action stands in line AI NPC in the same way as it puts scripts (`AI_OutputSVM`, `AI_TurnToNpc`, ...). Urgent `fight` and `flee` immediately establish the native state and interrupt the previous queue; the rest of the action remains in line. When the class is over, the engine itself returns NPC to routine.
- Target: `args.npc` by default `PLAYER`.
- Refusal (`rejected`): NPC bottom `attach` or in a native dialogue, unconscious or dead.

| `action` | `args` | What it does |
|---|---|---|
| `say_svm` | `svm` (for example `NOTNOW`), `overlay`=false | turns to the goal and says the native voiced line in his voice; `overlay` — screams on the move, without turning: the body continues |
| `turn_to` | — | turn around |
| `look_at` | `ms`=3000 (0,5–10 s) | he looks at the target, then looks away |
| `play_ani` | `name` (for example `T_GREETNOV`) | turns and plays animation |
| `go_to_npc` | — | he comes to the goal and turns to it |
| `turn_away` | — | turn away |
| `fight` (v6) | `npc`, `svm?`, `reason?` (v44, constant `AR_*`), `deed?`=false, `nonlethal?`=false (v47) | native combat (`ZS_ATTACK`) with the aim of; immediately interrupts the turn of the previous occupation and hearing, prepares weapons. `svm` — crying with your SVM line on top of a new fight. The reason is put as in `B_Attack`, without recounting the crime. `deed:true` gives one `npc_deed` at the first target loss. With `deed:true` or `nonlethal:true`, NPC combat with NPC uses safe `AR_NONE` and death and finish protection. `npc_idle`, when NPC was out of state (up to 120 s) |
| `steal` (v47) | `chest` or `item`, `what?`, `count`=1, `deed:true` | stealing from someone else’s chest (`chest` — id, `what` – symbol of a thing) or lifting someone else’s thing of the world (`item` – symbol of a thing). NPC he comes and performs the native action; transfer `npc_deed`. Details — [affairs NPC](#things-npc-v47) |
| `flee` (v6) | `svm?` | native flight (`ZS_FLEE`) from the target, immediately interrupts the previous occupation; `svm` — run-shoot |
| `draw_weapon` (v6) | `kind`: `melee` / `ranged` | weaponize |
| `remove_weapon` (v6) | — | put down |
| `start_activity` (v6) | `state` (`ZS_*`,  `ZS_SIT_CAMPFIRE`), `waypoint` (exact name), `minutes`=60, `arrive`=false, `radius`=500, `catalog_only`=false (v65) | the activity as set by the record of the schedule (`TA_*`), now and on `minutes` game time; then the order goes on by itself. `npc_idle`, when NPC came out of this state. With `arrive` (v15) before, `reason: arrived`: NPC in this state, its AI turn is empty (reached) and to a point no more than `radius` cm. With `place` (v38) NPC immediately stands at the point, as the engine puts everyone on the ordering points when the clock jumps forward (hero's dream): so the meeting is not lost if the hero overslept it (meetings.py) |
| `set_routine` (v6) | `name` (for example `START`) | another option (`Npc_ExchangeRoutine`, `Rtn_<name>_<id>` function) is effective immediately |
| `give` (v15) | `npc` (NPC), `item` (symbol of the subject, for example `ITMI_GOLD`), `count`=1 | it approaches the target if it is further than 3,5 m, turns to it and gives the object as (much as there is, no more `count`). `npc_idle`: `done` —  `failed` with `detail` – not reached, no goal or no subject. Failure – NPC has no object or goal is a hero: the hero of things pass only by transactions. With v39, denial and for mission subject matter (`a mission item: …`); other rules – what the plot checks with NPC, things plot – on the server (errands.py) |

**Threats to Free NPC – Behavioral Model First** (v6).
- **Enabling.**  `threat_control{hold:true}`: This is what `serve` does with a behavioral model if not specified `--no-hold-threats`.
- **Bandits (v49).**  `threat_control{bandits:true}` Independent Field Includes Holding a Meeting With a Bandit. It's off by default in the bridge; the normal server does not include it yet e2e `bandit_hold`.  `bandits` does not change `hold` and `deeds`.
- **Retention.** The bridge delays NPC scripts threatening perception and sends `perception_held` (`hold`, `npc`, `kind`, `other`, `other_name?`, `distance?`, `detail?`). Holding: A monster that NPC senses (`ASSESSENEMY`) or growls at (`ASSESSWARN`), — `monster_near`; monster-attack NPC (`ASSESSDAMAGE`, `ASSESSOTHERSDAMAGE`).
- **What's not holding:** NPC, who is already fighting scripts, is in conversation or is captured by another owner; the actions of the hero are handled separately with v44.
- **Signals of the meeting (v49).** Within `EventRadius` (30) m from the hero free living man `GIL_BDT`hostile `other`, hold `ASSESSENEMY` and for the hero `AIV_EnemyOverride==0`, `ASSESSPLAYER`: `perception_held{kind:"bandit_enemy", npc, other:"PLAYER"|<id спутника>, other_name, distance}`. Companion determined `AIV_PARTYMEMBER`; `AIV_EnemyOverride` the bandit does not exclude `ASSESSENEMY` (the signal is needed for the cave trinity, Alvarez and Engardo). When `AIV_EnemyOverride` `ASSESSPLAYER` remains scripted: `B_AssessEnemy` returns `FALSE`, and `B_AssessPlayer` can begin a native important dialogue. Free human companion under his scripts keeps `ASSESSENEMY` from hostile person `GIL_BDT`: `kind:"party_enemy"`, `other` — id bandit. NPC  `BodyController` is not held under the same conditions. `ASSESSPLAYER` checked by disassembler of the installed `GOTHIC.DAT`: `B_AssessPlayer` calls `B_AssessEnemy` (bytecode 310536 → 298410). Individual perceptions of weapons, strike, murder, theft, as well as `ASSESSWARN`, `ASSESSFIGHTSOUND` and damage are not included in this filter.
- **Verdict.** Server responds `hold_verdict` (`hold`, `to`):
  - `server` — model took over the body (`fight`, `flee`, call for help – screaming on the run and running) or the body is still busy with this decision. The bridge checks the target of `other` and the actual body owner: a registered combat provider (`BodyController`) or native combat/flight without the usual `attach`; or else it gives a preconception to scripts. If you successfully transmit repeats of this perception from the same `other` scripts do not receive 5 s;
  - `scripts` — the perception is now going away to scripts, and they react as usual.
  - `parley` (v49) — only `bandit_enemy` / `party_enemy`: `hold_verdict{hold, to:"parley", ms}` whole `ms` from 1000 up to 15000. The bridge swallows perceptions and repetitions of the same pair (`self`, `other`) until the end of the lease; the next time after the deadline creates a new `perception_held`. Renting does not own the body: `npc_act fight` and script `B_Attack` are working immediately, and already struggling NPC comes out of the filter.
- **No verdict**  0,6 with or after server shutdown, the retained goes to scripts.
  Missed meeting verdict removes all lease `parley`; they also remove server shutdown, `bandits:false` and world change. After removal, further behavior is vanilla until the new signal receives a new lease.  `server` rule with mandatory real fight/flight for previous threats.

**Server → game: `routine`** (`req`, `npc`, v6) — routine NPC. The answer is `routine` (`req`, `npc`, `current`, `entries[]`, `routines[]`, `event_activities[]`  v65, `error?`):
- `entries` — recording schedule: `start`, `end` (game time "ChCh:MM"), `state` (`ZS_*`), `waypoint`;
- `routines` — the schedule options that are in the scripts for this NPC (names for the `set_routine`);
- `event_activities` —  `ZS_*` names with the current event performer in the downloaded game. When recordings or events are turned off, the list is empty. Old bridges lower the field;
- `current` — the script state in which NPC is currently.

The planner compares his own NPC classes and habits with the `event_activities`. In `args.catalog_only:true`, he asks the game to repeat the check before launch. If the recording is unavailable, NPC is fighting or is already performing the requested state, the game responds to `npc_act_result` with `rejected` status before changing the action queue.

Example, Xardas: `ZS_READ_BOOKSTAND` in `NW_XARDAS_TOWER_IN1_28` round the clock; variant `PRESTART`, `START`, `RITUALINNOSEYEREPAIR`, `RITUALINNOSEYE`, `TOT`. In the server console, the command `schedule [npc]`.

The planner’s decisions are transformed into these actions `GameApplier` ([brain/apply.py](../server/src/gothic_ai/brain/apply.py)).

## Story graph (v8)

What dialogues NPC offers, decides the plot graph ([story-graph.md](story-graph.md), stage 3).
- In the bridge: [Jivat/ai_bridge/dialoggraph.cpp](../Jivat/ai_bridge/dialoggraph.cpp), through engine hooks in `GameScript::dialogChoices`, `Npc_CheckInfo`, `updateDialog` and `exec`.
- On the server: [story.py](../server/src/gothic_ai/story.py).

Without edits, each dialogue is shown according to the condition of scripts. Editing can do three things:
- turn off the dialog or answer (`Info_AddChoice`);
- add to the scripting condition your;
- add dialogue from the director: his lines and effects play the bridge.

**Server → game: `graph_patch`** (`req?`, `replace`, `ops[]`). The transactions are applied in order. `replace: true` first-sets off. If some operation fails, the rest will still apply, and `result.error` lists the unpassed ones: `op 0: condition: no variable X`.

| `op` | Fields | What it does |
|---|---|---|
| `disable` / `enable` | `node` | turns off or returns the dialog ( `C_INFO` symbol), the response (symbol of its function) or the director's dialog |
| `condition` | `node`, `expr` | the condition is added to the script (through "and"). `expr: null` removes added |
| `add_node` | `node{}` | the director's dialogue, see below |
| `remove_node` | `node` | removes the director's dialogue |
| `told` | `node` | he has already chosen this director’s dialogue: without `permanent`, it is no longer offered |
| `program` | `node`, `part`?, `steps` | (v23) director's program instead of script, [below](#programme-programmes-v23) |

**Expressions** — in the same form as JSON, which is written `storygraph` ([gamedata/storygraph.py](../server/src/gothic_ai/gamedata/storygraph.py)): `["&&", ["==", ["var", "MIS_X"], ["int", 1]], ["call", "NPC_KNOWSINFO", ["inst", "OTHER"], ["sym", "DIA_X"]]]`.
- They are counted on live VM, the engine functions are his: `self` — NPC, `other` - hero.
- The bridge checks when receiving that names exist, the engine functions have the correct number of arguments, and the scripting functions in the expression rise.
- A condition that cannot be calculated leaves the dialogue as the scripts see it and is written in the log.

**Director's dialogue** (`add_node.node`):

| Field | Purpose |
|---|---|
| `id` | your id, not a script symbol (`DIR_WOLVES`) |
| `npc` | symbol NPC |
| `description` | menu line ( `important` does not need a menu line) |
| `nr` | menu space as `nr` y `C_INFO` |
| `important` | NPC he starts talking to himself as if he `C_INFO` |
| `permanent` | it is also available after the selection ( `important` does not exist) |
| `condition` | expression; no, always |
| `lines[]` | `{speaker: "self"/"other", line}` — original line with voiceover, or `{speaker, text}` - its own, so far only subtitles |
| `program` | (v23) program steps like an operation `program`;  `effects`, `self` — NPC, `other` – Hero. Can do everything that the program vanilla dialogue: any function of the engine and scripts |
| `effects[]` | `{do: "give", item, count, to: "other"/"self"}`;  v39 `to: "npc"` and `npc` (symbol) – NPC gives another NPC, an assignment away from the hero;  `a mission item: …`, `check` checks that NPC has everything; `{do: "xp", amount}`, `{do: "set", var, value}`, `{do: "journal", topic, text, status}` (creates a mission theme, sets it a status — `LOG_RUNNING` by default, `LOG_SUCCESS`, `LOG_FAILED`, `LOG_OBSOLETE` — and records it;  `text` – status only,) `{do: "end"}` (end of conversation) |

Replies queue up like `AI_Output` in dialog function. Effects are performed immediately upon selection, as in scripts. They are called scripting functions: `B_GiveInvItems`, `B_GivePlayerXP`, `B_LogEntry`, `AI_StopProcessInfos`.

### Programme programmes (v23)

Functions of dialogues (condition, dialogue itself, answer option) graph executes programs - steps in the order of bytecode ([story-graph.md](story-graph.md#execution-without-vm-calculation)). The director can put his program instead of scripting.

**Operation `program`** in `graph_patch`:
- `node` — dialog ( `C_INFO`) symbol or response (symbol of its function);
- `part` — the `information` dialogue (by default) or `condition`;
- `steps` — stepping-step; `null` returns the staffing program.

Bridge checks program when receiving:
- names;
- engine and script functions receive as many arguments as they accept;
- the record is in a variable or field, not a constant;
- the condition returns value, the function of the dialogue does not;
- the original lines are in the game.

The error comes in `result.error`, for example `op 0: program: CREATEINVITEMS takes 3 arguments`. If the name is missing in a busy world, the bridge writes the reason in the log, and the game executes a regular prepared program.

**Steps** — JSON, expressions as conditions but taken as written: nothing folds, `&&` and `||` count both sides as VM.

| `do` | Fields | What it does |
|---|---|---|
| `call` | `call` | calling engine function (`["call", …]`) or scripts (`["fn", …]`) |
| `set` | `target`, `value` | record: `["var", X]`, `["var", X, i]`, `["field", inst, "AIVAR", i]` or variable instance (`["inst", X]`) |
| `if` | `cond`, `then[]`, `else[]`? | branching |
| `return` | `value`? | finish; y condition, with meaning |
| `say` | `speaker`: `self`/`other`, `line` or `text` |  `AI_Output`: original (`line`, with voiceover) or own (`text`): NPC has its voice (v26), the hero has a subtitle |
| `choice` | `text`, `steps[]`, `id`? | (v24, only in the director's dialogues,) a response option like `Info_AddChoice`: the dialogue window offers it after the lines; `steps` they are performed when the hero chooses him, and they can offer options themselves. Selected no longer offered. `id` default: id dialog and option number in the program (`DIR_X.1`); he gets it `dialog_chosen` |
| `clear_choices` | — | (v24) the dialogue does not offer anything else `Info_ClearChoices` |

The director’s dialogue response options are in the order in which the program suggested them ( `Info_AddChoice` ’s last is the first). When a dialogue is re-chosen, its former variants are reset. Vanilla dialog options are via `INFO_ADDCHOICE` with optional function: steps `choice` in the program instead of scripting bridge does not accept.

**Server → game: `story_program`** (`req`, `node`, `part`="information", `own`=false). The program that the function is currently performing: `result.value` = `{node, fn, returns, patched, steps}`. `patched` — I'm a director. With `own: true` (v25) - a scripting program, even if there is a director's program: edits are built from it, which are recalculated the (consequences of lies). No `-devmode`. When you give it to `program`, you get the same function: it is tested on all dialog functions (`storygraph --exec --via-json`).

The server checks the editing with the validator ([validator.py](../server/src/gothic_ai/validator.py), [programs.py](../server/src/gothic_ai/programs.py)):
- the program instead of the end of the quest must still end it, otherwise the quest remains without an end;
- `KAPITEL` change of the chapter (`B_Kapitelwechsel`) is not affected by the program;
-  NPC 's storyline dialogues are not correct;
- there is no repair of the program, only the effects of the original ending.

Server console: `graph program <node> [condition] [<json>|-]`.

### Voice of the director's lines (v26)

His lines of `lines` with `text` in his dialogues and `say` steps with `text` sound like his live lines in NPC’s voice.

**Game → server: `line_voice`** (`npc`, `name`, `line`, `text`). The bridge put the line in line for id `AIB_G<n>` and asks her to voice it.
- The server synthesizes the text with the voice NPC (the same voice and persona what is in conversation) and sends for the same `line` ordinary `say` (`stream: true`, `rate`), `say_audio` and `say_end`.
- The voice comes to the line, which is already in line: no new one appears, no check "can NPC talk" is not, he is already in dialogue.
- If the line starts before the voice, the voice is heard from the moment of arrival, and NPC waits for it to finish.
- If NPC has already moved to the next line, the late voice does not sound.
- Without voice service, the line remains a subtitle. The hero's lines are not voiced: his voice is original.

The dialogue window waits for the second participant to say (`speechLeft`): a late voice would otherwise overlap the next line. This does not affect vanilla dialogues: the window timer is not shorter than the pause of the speaker.

**Game → server: `dialog_chosen`** (`npc`, `node`, `made`). The player chose a dialogue or a response and he worked out. `node` —  `C_INFO` symbol, symbol of the option function or id dialogue of the director (`made: true`).

**Storage.** The server writes each received edit to the branch memory log (`memory.sqlite3`, `kind='patch'`). There you go `told`when it comes `dialog_chosen` with `made: true`. After each recording, the server sends `memory{branch, seq}`, the game puts `seq` in storage.
- The download starts a new branch, and the parent’s log is copied to it `seq`.
- At the beginning of each session, the server sends `graph_patch` with `replace: true` and all the branch edits.
- Therefore, after downloading, exactly the edits that were made before saving, like the rest of the world, return.

**Convergence with VM in a live game.** With `-devmode` (or `GOTHIC_AI_STORYCHECK=1`), the bridge counts each scripting condition in a raised form and writes the discrepancies in the log: `[story] check: DIA_X vm 1, model 0: …`.

**Debugging** (`debug`, only `-devmode`):

| `cmd` | Fields | `result.value` |
|---|---|---|
| `dialogs` | `npc` | the dialogues that NPC offers now are in order of the menu; `important` common |
| `choose` | `npc`, `node` | —; playing the dialogue as if it was selected on the menu;  v24 and the answer that the director's dialogue is now offering |
| `choices` | `npc`, `node` | (v24) the options that the `node` dialog (or its chosen variant) offers after the lines, as asked by the dialog box: `[{id, text}]` |
| `talk` | `npc` | (v24) hero talks to NPC as an action key: opens a dialogue window |
| `menu` | — | (v24) what the dialog box offers now: menu lines; empty while the line sounds or the window is closed |
| `menu_pick` | `text` | (v24) selects a window point with this line, like a player with keys |
| `eval` | `expr`, `npc?` | meaning of expression: number, string, symbol of an instance or `null` |
| `check` | — | every NPC in the world collects a menu, every condition is checked with the raised menu: `{npcs, computed, differ, differences, programs}`. The conditions are applied together with their effects (`C_Beklauen`, `Npc_SetRefuseTalk`). `programs` — dialog functions that the graph executed, not VM ([Execution without VM](story-graph.md#execution-without-vm-calculation)): `{on, runs, failed, vm}`, where `vm` is functions that the program did not read and remained VM;  v23 also has `replaced` – how many director programs are worth instead of scripting, and `director` – how many times the director’s programs and his (dialogues are executed). Field optional |

Server console: `graph`, `graph hide|show <node>`, `graph cond <node> <json>`, `graph add <json>`, `graph remove <id>`, `dialogs`, `choose <node>`, `eval <json>`.  Marvin: `ai dialogs <npc>` console, and `ai status` shows graph.

### Director's Variables (v29)

The state of the plot of the director - the stages of his quests, flags, counters ([director.md](director.md)).

**The game is called `vars` operation in `graph_patch`** — `{"op": "vars", "vars": {"DIR_Q1": 0}}`: name starting-point.
- Names begin with `DIR_`, meanings integer. The name taken by the script symbol is rejected.
- The bridge starts the variable of the true global script variable (`DaedalusScript::add_int_symbol`, [VENDORED.md](../Jivat/lib/VENDORED.md)). Terms, programs, effects (`set`) and `story_state` read and write it by name as scripting.
- The game saves it along with script variables. When you download the save, it is re-started with its value (`GameScript::loadVar`).
- The operation is repeated in each session along with the rest of the branch edits. The variable that already exists retains its value: the initial is only put when it is started.
-  `vars` should be done before the dialogs that read the variable.

**Debugging:** `player_take` (`item`, `distance`, default 500 cm) - the hero picks up the nearest such object from the ground, as his key.

## The director's hands in the world (v8)

For director's orders, consequences of lies and quest repairs ([story-graph.md](story-graph.md), stages 4–5). In the bridge - [storyworld.cpp](../Jivat/ai_bridge/storyworld.cpp), on the server - [chronicle.py](../server/src/gothic_ai/chronicle.py), [quests.py](../server/src/gothic_ai/quests.py) and [director.py](../server/src/gothic_ai/director.py).

**Server → game:**

| `type` | Fields | What it does |
|---|---|---|
| `story_spawn` | `req`, `instance`, `tag`, `count`=1, `near`=hero, `distance`=600, `waypoint`? | `count` creatures near NPC under the label. They are placed next to each other, on the line from NPC to the hero;  `waypoint` - at this point, as it is put `Wld_InsertNpc`. `result.value` — how many |
| `story_watch` | `npcs[]`, `owner`="" | NPC, the game tells the distance of each living creature. The list replaces the previous list of the same `owner`; all lists are combined |
| `story_tag` | `req`, `tag`, `npcs[]` | NPC, they are already living in the world, under the label - like the creatures of a director: their deaths and distance to them come to `npc_died` and the filmmakers `story_world`. `result.value` — how many have we found |
| `story_effect` | `req`, `npc`, `effects[]` | effects through the functions of the scripts themselves, `self` — NPC, `other` – hero. The same as the director's dialogues (`give`, `xp`, `set`, `journal`, `end`), and two more: `attack` — `B_Attack`, `reason` is the `AR_*` constant, by default `AR_NONE`: hits until the hero falls, not to death; `refuse_talk` — `Npc_SetRefuseTalk`, `seconds`; `calm` (v20) — NPC stops fighting with the hero and keeps it: attitude to the hero through `B_SetAttitude` (`attitude` is the constant `ATT_*`, by default `ATT_NEUTRAL`), the fight with him is terminated, NPC removes the weapon and returns to routine. During these three times, the bridge releases NPC if it is under control. If the NPC body is conducting P30, the bridge does not apply anything and responds with a `body control is releasing…` error: the body is released at the nearest safe border, and the server (`GameLink.story_effect`) sends a request again every 50 ms before its deadline. `routine` — change of routine, as in dialogues (`B_StartOtherRoutine`): `npc` is the symbol NPC (by default this), `routine` is the name (`START`). `knows` (v31) — he heard the NPC (`info`, the symbol of `C_INFO`) dialog as if he had been played: the menu no longer offers it, `Npc_KnowsInfo` sees it. `party` (v30) — `value` 1  0: NPC in the hero's scripting squad (`AIV_PARTYMEMBER`), as it is noted by the companion dialogue: for his murders, the hero is given experience (`ZS_Dead`), and `hero_kill` comes about them. `check: true` (v10) — all or nothing: First, it is checked that each giver has everything he gives `give`; if not, nothing happens, `error` is missing: `missing: hero ITMI_GOLD 30 (has 12)` |
| `story_nearby` | `req`, `npc`, `radius`=2000 | radius NPC: `result.value` = `[{npc, name, distance, guild}]` |
| `story_state` | `req`, `vars[]`, `npcs[]`, `near`?, `knows[]`, `symbols[]`, `items[]`, `deed_target`? (v47) | what the Director's Rules Read (Stage 5). `result.value`: `vars` — globalism `int`; `npcs` — `{state: "alive"/"dead"/"absent", name, distance, seen}`, if you're given NPC `near`: `distance` -- in cm from it, dead or alive, `seen` -- is it seeing it now, with engine vision (v12); `knows` — did the hero hear the dialogue; `symbols` — what is the name in the scripts: `npc`, `item`, `info`, `var`, `const`, `func`, `other` (no unknowns in the answer); `items` —  `item_values` – their basic prices in gold per piece (v67); `dialog`, `cutscene` — is there a dialogue or a video; `day`, `hour`, `minute` — play-time; `deed_target` — [steal-check](#things-npc-v47) |
| `story_people` | `req` | all the people of the world, for rumors (stage 5): alive, without a hero and monsters. `result.value` — `[{npc, name, guild, routine: [{start, end, state, waypoint, pos?}]}]`; `start`, `end` —  `pos` – where is the order point, if there is one in the world |
| `story_eval` | `req`, `npc`, `exprs[]` | live-word VM, `self` — NPC, `other` hero; without `-devmode`. Of the engine functions, only those that read the world ( `Npc_CheckInfo`: is there a meaningful dialogue waiting for them). `result.value` — the value of the expression, `null`, if not considered |

For `story_effect give` with `check:true`, the real giver is checked
`to:"npc"` it's the original NPC, even when the hero doesn't have that thing. Primary `to:"other"`
 NPC is the hero, and `to:"self"` is the hero NPC. All items are checked before transfer;
the lack of the right giver cancels the whole set of effects.

### Knockout and injuries resulting (v59)

`story_effect{npc, effects:[{do:"knockout", by, loss}]}` finishing off long-range non-death battle:
`npc` (`self`) —  `by` is the name of the winner's court, `loss` is the integer ≥ 0.
`story_effect{npc, effects:[{do:"wound", by, loss, by_loss}]}` it is completed at the limit of 120 s
without a winner: `loss` - loss of HP `self`, `by_loss` - loss of HP `by`, both integers ≥ 0.
Check is made in [`knockout.h`](../Jivat/ai_bridge/knockout.h) and is performed before any
changes in the set of effects, regardless of `check:true`: Failure does not change anything. Both effects
use one test of participants.

Both NPC they must exist, be different living people (`guild < GIL_SEPERATOR_HUM`),
not a hero, not a `isDown`/unconscious, not immortal. None should have
`NpcProcessPolicy::AiNormal`: this is the simulation boundary in 30 m from the hero; if the hero's already here,
the server should move to close combat bodies. Body under `BodyController::owns` (including P30)
external management is also prohibited; the effect does not take control.

The cause of the effect failure begins with `knockout:` or `wound:`; for the missing `npc`, the total
reply `no npc <instance>`:

- `needs by`, `loss must be a nonnegative integer`,  `wound` also has `by_loss must be a nonnegative integer` as an incorrect field;
- `no npc: by`, `same npc` — absent second participant or concurrent participants;
- `not human: self/by`, `hero: self/by`, `dead: self/by`, `down: self/by`, `immortal: self/by` —
  inappropriate state (in the answer, one side is indicated instead of `self/by` );
- `inside simulation: self/by` — any of the participants already `AiNormal`;
- `body controlled: self/by`, `external control: self/by` — body already being controlled.

 `knockout` in one tick HP winner becomes `max(1, hp − loss)`: he remains alive and on his feet,
in addition, the `loss` is greater than the HP;  `loss=0` health does not change.
The lost person’s close-quarter weapon (`currentMeleeWeapon()`) is transferred from his/her home
equipment on the ground at the feet of a separate object with the owner-loser, as in the case of a native
`MdlVisual::dropWeapon`. No weapons, nothing falls.
The loser's `lastHit` then gets the winner and `Npc::onNoHealth(false, HS_NoSound)`
launches native knockout: HP 1, `ZS_UNCONSCIOUS` with `other` = winner, crash animation.
Climbing through 20 c and `ZS_HEALSELF` lead to the previous scripts.

The effect does not deliver `ASSESSDEFEAT`, `ASSESSOTHERSDAMAGE`, `ASSESSMURDER`, does not create the hero's affairs
 `npc_deed` doesn't change the relationship. The truth about witnesses is led by the server.
A successful `result.value` contains a `winner_hp` — HP after application – and `dropped`:
name of the instance of the fallen object or `null` if the weapon was not.

 `wound` HP `self` becomes `max(1, hp − loss)`, HP `by` — `max(1, hp − by_loss)`.
Zero losses don't change HP; loss of more than HP leaves 1. Both remain on their feet: knockout,
weapons fall, changes in `lastHit`, perceptions and control transfers no.
Successful `result.value` contain `self_hp` and `by_hp` — HP both after application.

### Transfer from the chest by the end (v48)

`story_effect{npc, effects:[{do:"chest_take", chest, item, count}]}` carries things out
`chest` inventory NPC from the field `npc` (`self`). `chest` — former id from `npc_chests`,
`item` — symbol of the object, `count` - positive amount. NPC he doesn't go to the chest and play
animation; the chest is not opened, there is no perception of scripts and `npc_deed`. Owner, witnesses and
the individual facts of the case are determined by the server.

All right `chest_take` they are tested before any effect is performed, even without `check:true`: the chest exists,
the quantity requested is the whole, the thing has no `ITEM_MISSION`. Repeated requests for one thing from
one chest is added. Refusal (`no chest …`, `missing: chest CHEST ITEM 4 (has 3)` or
`a mission item: …`) cancel out the whole set of effects; partial transfer. Scene affiliation
things beyond `ITEM_MISSION` are checked by the server via `storyguard` before sending a command.

Read-only fields added to the v48:

- `npc_view.theft_range` — `perceptionRange(PERC_ASSESSTHEFT)` in centimeters, including far away;
  the reading does not include the handler and does not deliver perception.
- `story_state.npcs[символ].pos` — the actual `[x,y,z]` coordinates of the requested NPC.

To calculate the distance, `story_state.npcs[символ].pos` (v48) returns the present position `[x,y,z]`
every NPC requested that is available in the world, including outside the `AiNormal`. The field only reads
`Npc::position()`; it doesn't move the body, it doesn't run a simulation.  `state:"absent"` has no coordinates.
 `PC_HERO` character can be requested by the same `npcs[]` character, having a common time limit
for his position and long-range positions NPC. Older answers without `pos` are still valid.

**Game → server:**

| `type` | Fields | When |
|---|---|---|
| `npc_died` | `npc`, `name`, `tag?`, `killer` | died person tag-bearer. `killer` — `PLAYER`,  NPC symbol, or empty if no one beats |
| `hero_kill` | `npc`, `name`, `guild`, `monster` | (v17) the hero killed someone, a human or any creature, with or without a mark; with v30 - and a member of his squad ([below](#hero-squad-v30)). `guild` — script-number (`GIL_*`).  NPC orders believe killed on him ([below](#instructions-v17)) |
| `story_world` | `tags[]`: `{tag, alive, dead, near[]: {npc, distance, seen?}}` | once a second, as long as there are marks. `seen` — the distance to the nearest living NPC sees (v12); no, he doesn't see anyone |

Labels live as long as the world lives: downloading them resets. The creatures remain in preservation, but the bridge no longer recognizes them.

## Deals (v10)

 NPC 's deal with hero ([npc-tools.md](npc-tools.md#deals)). In the bridge - a window in [chatoverlay.cpp](../Jivat/ai_bridge/chatoverlay.cpp), on the server — [deals.py](../server/src/gothic_ai/deals.py).

With v67, the NPC image includes the base price (`Item::cost()`) for each item.  `story_state{items:[...]}` returns the names and base prices of requested items from the native catalog (including mod items) by their symbols. This allows you to evaluate the thing that the hero called, keeping the contents of his inventory secret. Zero means the known zero price. The unknown symbol and the old bridge have no price.

**Server → game:**

| `type` | Fields | What it does |
|---|---|---|
| `deal_show` | `deal`, `version`, `npc`, `npc_gives[]`, `hero_gives[]` | window of the transaction side (contract on parchment), management does not take. Each side - `[{item, count, text}]`: `text` - as the window shows it; empty `item` is a condition that is not a thing now (forgive lies, keep quiet, debt for later), its game does not test. The new version of the same trade replaces the one shown, the modified lines are marked with 4 s The same version again - only allows you to press Y (again the server answered the answer). What the hero lacks from `hero_gives`, the game checks each tick and marks in red |
| `deal_hide` | `deal` | window leaves: deal is done, withdrawn or conversation is over |

**Game → server:**

| `type` | Fields | When |
|---|---|---|
| `deal_accept` | `deal`, `version` | player presses Y: the hero has everything he gives, conditions have not changed for the last second, there is no pause. `version` — screen-size; the other server does not execute |
| `deal_decline` | `deal`, `version` | player presses N: The window in the game is gone. The server closes the transaction, NPC learns about the refusal and can offer otherwise (new `deal`) |

Y  N only works as long as the input line is closed; when the window is open, N does not open the diary (it remains open L). The window goes away when you download and when you lose communication with the server. Debugging (`-devmode`): `debug` with `cmd: "deal"` - what the window shows `cmd: "deal_accept"` / `"deal_decline"` – Press Y / N as a player.

## Instructions (v17)

Rewards over inventory and commissions with reward ([contracts.md](contracts.md)). On the server - [contracts.py](../server/src/gothic_ai/contracts.py) and [deals.py](../server/src/gothic_ai/deals.py), in the bridge - [storyeffects.cpp](../Jivat/ai_bridge/storyeffects.cpp) and [storyworld.cpp](../Jivat/ai_bridge/storyworld.cpp).

New effects `story_effect`:

| `do` | Fields | What it does |
|---|---|---|
| `create` | `item`, `count` | `CreateInvItems`  NPC (`self`): the item from his stash is given as follows `give`. With `check`, the created NPC is counted as its own |
| `teach` | `teach`, `arg`, `count` | the teaching function of scripts, as in the teacher’s dialogue (`self` – teacher, `other` – hero), it takes the learning points itself. `teach`: `attribute` — `B_TeachAttributePoints(arg = ATR_*, count очков)`; `fight` — `B_TeachFightTalentPercent(arg = NPC_TALENT_1H/2H/BOW/CROSSBOW, count процентов)`; `thief` — `B_TeachThiefTalent(arg = NPC_TALENT_PICKLOCK/SNEAK/PICKPOCKET/ACROBAT)`; `circle` — `B_TeachMagicCircle(count = 1–6)`; `rune` — `B_TeachPlayerTalentRunes(arg = SPL_*)`; `alchemy` — `B_TeachPlayerTalentAlchemy(arg = POTION_*)`; `smith` — `B_TeachPlayerTalentSmith(arg = WEAPON_*)`; `trophy` — `B_TeachPlayerTalentTakeAnimalTrophy(arg = TROPHY_*)`. The limit of the teacher bridge does not set (1000 points, 100%): how much to teach - decides the server |

With `check: true`, the bridge first counts all `teach` learning points – just as the teaching function itself (`B_GetLearnCostAttribute(other, arg) × count`, `B_GetLearnCostTalent(other, arg, 1) × count` for weapons, `B_GetLearnCostTalent(other, arg, 1)` for stealing skills, `B_GetLearnCostTalent(other, NPC_TALENT_*, count или arg)` for the rest; smoothly `GOTHIC.DAT`). Not enough, nothing happens, `error`: `missing: hero LP 20 (has 2)`. The server puts `teach` first, the experience (`xp`) last.

`debug kill`  `by` now records the killer (`lastHitBy`) as a fatal blow: so `hero_kill` comes from the test bench.

## Perception NPC (v11)

What NPC perceives now: where he is, what he is doing, the hero he sees. Bridge: [npcview.cpp](../Jivat/ai_bridge/npcview.cpp), server: [perception.py](../server/src/gothic_ai/perception.py).

**Vision is a motor,** as in scripts (`Npc::canSeeNpc`): Head field of view ±100° and beam, within `senses_range` NPC, no further than 30 m. The companion (scripted `AIV_PARTYMEMBER`) sees live monsters hostile to him or the hero up to 40 m, with the same field of view and beam. You can't see behind the wall or through the ceiling. Closer 15 m NPC he sees those who are out of sight, sideways or behind their backs, if there is nothing between them (v18, `noticed`).

**Server → game: `npc_view`** (`req`, `npcs[]`). The answer is `result.value`: species NPC, unknowns are missed.

For the scene preparation in `-devmode`: `debug npc_los` (`npc` - observer `to` ) returns `distance_cm`, `center_clear`, `head_clear`, distance and free whether the beam from his eyes to the center/head of the target is within 50 m, without limitation to the usual range of vision and sector. The team doesn't change anything in the world.

**Game → server: `npc_views`** (`t`, `views[]`). Once per second, views up to 12 NPC, closest to the hero in 20 m.

**Type NPC:**

| Field | Purpose |
|---|---|
| `npc`, `name` | name |
| `waypoint`, `nearest_waypoint` | nearer and nearer |
| `indoors`, `room_guild?` | under the roof (engine portal); script-guild room |
| `state`, `body`, `mob?` | scripting; body: `stand`, `walk`, `run`, `swim`, `sit`, `lie`, `mob`, `item`, `down`, `dead`; what it uses (bench, anvil) |
| `theft_ready?` | v44, observation only: the readiness of the native handler `ASSESSTHEFT`; general gate of readiness - below |
| `others_damage_ready?` | v47, observation only: the readiness of the native handler `ASSESSOTHERSDAMAGE`; general gate of readiness - below |
| `others_damage_range?` | v47, observation only: native range `ASSESSOTHERSDAMAGE` in centimeters from `percRanges`, with a spare `senses_range`; it is the delivery distance from the victim, not the distance to the perpetrator |
| `theft_range?` | v48, observation only: `perceptionRange(PERC_ASSESSTHEFT)` in centimeters, including spare `senses_range`. Available outside of `AiNormal`, regardless of `theft_ready`; reading does not include callback and does not deliver perception |
| `weapon` | got: `none`, `fists`, `melee`, `ranged`, `magic` |
| `in_hands?` | `{item, name}` — what is it that keeps for class (beer, broomstick) |
| `hp`, `hp_max` | health |
| `time` | game hours: minutes from the start of the first day (v12) |
| `hero` | hero as he looks for NPC (field below) and `seen`: does he see him. Heroes are always there: if he speaks, NPC hears him. `focus?` — who the hero is looking at (his trick in the game), id (v18) |
| `sees[]` | whom NPC sees, near first, no more 12 |
| `items[]` | v22: which lies on the ground and is visible NPC, near first, no larger than 6, in 15 m ([below](#objects-on-the-ground-v22)) |

`theft_ready`  `others_damage_ready` reads state without including perception and
script-inducing.  callback is on, the native state has already begun, NPC —
person (`guild < GIL_SEPERATOR_HUM`) with complete processing (`AiNormal`) is alive,
conscious, free from external and combat control, outside of conversation and attack.
General assistants for scene preparation in `scenarios/common.py` are waiting for readiness
perception: Theft – `theft_ready`, witness to the attack —
`others_damage_ready`. Range, visibility and desired posture are checked separately.
The old bridge may not have a field; absence of evidence does not confirm readiness.
For the attack, the assistant checks the distance from the witness to the victim with the
`others_damage_range`, a the visibility checks to the culprit. `ZS_STAND_WP` not
 `ASSESSOTHERSDAMAGE`: `npc_deeds` script awaits native `ZS_WATCHFIGHT`
after the present pre-fight without `deed`, then the readiness of the callback;
the field of readiness itself does not include.

**What does the one you see look like:** `id`, `name`, `kind` (`human`, `monster`, `body`), `guild`, `distance` (cm), `state`, `body`, `moving`, `weapon`, `faces_you` (turned to NPC), `hurt` (less than half of health) `armor?` and `in_hands?` (`{item, name}`), `talking_to?` (whom he speaks to), `waypoint?` – the closest point of a person: where he was seen (v12). v18:
- `att`, `att_hero` — how he relates to this NPC and the hero, according to scripts (`Npc_GetAttitude`): `hostile`, `angry`, `neutral`, `friendly`;
- `from_hero` — where it is from the hero by where it is turned: `ahead`, `left`, `right`, `behind` (within ±45° forward or backward, the rest is sideways). Left and right – like on the player’s screen: the side is checked with the camera projection;
- `hero_cm` — heroism;
- `noticed` — outside the field of view of NPC, but near: he notices it.
- v43: `combat_target?` — the target of the native battle, id NPC or `PLAYER`; `fighting` — state of attack, including approach before first strike. It's not a hero's trick (`hero.focus`). The companion intercepts the visible monster with the goal of `PLAYER` in 25 m: he already attacks, or hostile to the hero and moves towards him.

**What the server does with it:**
- **Names are familiar only:** with whom NPC meets in routine or is connected with business ([social.py](../server/src/gothic_ai/social.py)), his order (paladins, militia, magicians, mercenaries).  NPC 's hero knows if they've spoken or if the hero has heard his dialogue.
- **Stranger by appearance, by armor.** The table is the same as the scripts in `C_PlayerHasFakeGuild`: in the armor of the militia, the hero for the stranger is a militiaman.
- **What NPC saw (v12):** meetings with the hero and friends - when (`time`), where (`waypoint` of the person you see, from the directory of places), where - remain in his memory ([sightings.py](../server/src/gothic_ai/sightings.py)).

## Necromancer's response (v13)

"Necromancer's Answer" ([xardas-wrath.md](xardas-wrath.md)) Ending: Server decides, game plays out.

| Type | Fields | What it does |
|---|---|---|
| `raise_dead` | `req`, `npc`, `spell?`, `card: {image, title, text}` | NPC he speaks his lines (they are in his turn), stands up, prepares the `spell` (`SPL_*`, default `SPL_SKULL`; he gives him) a rune and beats them until he falls; the hero, whom the spell did not kill, or to whom it for 7 and never reached, the game achieves health. Through 2,2 with NPC prepares a skeleton call, the body has a call light; hero stands up as a skeleton (`transformInto(SKELETON)`, `T_SPAWN`). Through 3,2, the screen goes black and shows `card`: the whole picture (png/jpg file, the game reads it), `title` and `text` under it; keyboard - the main menu. From the first step hidden strips, focus and messages of the game, with the fall of the hero - subtitles of the conversation. `result` it comes immediately (`ok`: Beginning) |

Without a server, the same thing runs the console: `ai necro <npc> [spell] [picture]`. Test test bench awaits stages: `waitai necro fallen|raise|risen|card`.

## Wolves hear the hero (v21)

The hero can calm the wolf with his voice ([beasts.md](beasts.md)). Bridge: [beasts.cpp](../Jivat/ai_bridge/beasts.cpp), server: [beasts.py](../server/src/gothic_ai/beasts.py). Wolves share the symbol (`WOLF`), so each has its own number per session: `WOLF#3`.

**Game → server: `beasts`** (`t`, `hero_weapon`, `wolves[]`). Wolves of the `GIL_WOLF` Guild are closer to the 25 m to the hero, twice per second as long as they are, and one blank list after the hero.

| Wolffield | Purpose |
|---|---|
| `id`, `name` | number-plate |
| `distance` | to the hero, sm |
| `state` | what he does to the hero: `threaten` (growls at him, `ZS_MM_THREATENENEMY`), `attack` (`ZS_MM_ATTACK`), `listen`, `calm`, `flee`; `fight` — fighting with another, `routine` - their own business |
| `hp`, `hp_max` | health |
| `focus` | hero looks at him |
| `sitting?` | calm and sat down |
| `hit_ms?` | how many times did the hero last hit him |
| `tolerant?` | left the hero alone (after `calm` or `flee`): his scripts do not see the enemy in the hero |

**Game → server: `beast_event`** (`npc`, `kind`, `detail`) — that bridge finished itself:
- `listen_over`: `close` — the hero came closer to 5 m, the wolf rushes; `left` — went beyond 15 m; `time` — I didn’t get the words back to scripts;
- `calm_over`: `left`, `time` — the wolf returns to his business and 2 mines do not touch the hero;
- `calm_broken`: `close` —  2 m, `hit` - the hero hit him or the wolf in 15 m away; wolf. `dead` — killed.

**Server → game: `beast`** (`req`, `npc`, `do`, `ms?`, `sit?`), reply — `result`.

| `do` | What it does |
|---|---|
| `listen` | waiting for the words of the hero `ms` (6 with default, no more than 15 c): alerted (`T_PERCEPTION`), turned to him, occasionally growls (`R_GROWL`). Four seconds of script growls don't go |
| `calm` | hero `ms` (no more than 2 mins) is missing: standing and looking at him;  `sit` sits down (`T_STAND_2_SIT`) until it fits. Closer 4 m stands up and growls (`T_WARN`) |
| `flee` | he runs away from the hero (`ZS_MM_FLEE`, scripts), then 2 mines does not touch him |
| `attack` | lash out (`ZS_MM_ATTACK`) |
| `resume` | back-script |

Debugging (`-devmode`): `debug player_hp` (`hp`) - Hero's health and limit, check in-game survives bites; `debug player_goto` with `pos` [x, y, z] A hero to this point in the world, to the ground there. Bridge console: `ai beast listen|calm|sit|flee|attack|resume [ms]` is the same for the wolf closest to the hero, without a server (test bench `scripts/bench.sh wolf`).

## Objects on the ground (v22)

2026-10-14 the author threw his letter under Cavalorna's feet and said, "Take it.". He replied, "I can’t even see where you threw him": the objects on the ground NPC was not seen at all. Bridge: [npcview.cpp](../Jivat/ai_bridge/npcview.cpp), [npccontroller.cpp](../Jivat/ai_bridge/npccontroller.cpp); server: [perception.py](../server/src/gothic_ai/perception.py), [npc_tools.py](../server/src/gothic_ai/npc_tools.py).

**In the form NPC — `items[]`**: what he sees on the ground. Motion vision, `Npc::canSeeItem`: field of view and beam to the frame of the subject.  3 m NPC notices the object and out of sight if there is nothing between them.

| Field | Purpose |
|---|---|
| `item`, `name`, `count` | symbol, name, how many in the pile |
| `distance` | to NPC, cm |
| `hero_cm`, `from_hero` | to the hero and where from him, as `sees[]` |

**Server:** in the setting, the "line On the ground: A sealed message (ITWR_…; 1 uh, at the hero's feet); heavy bitch (ITMW_1H_BAU_MACE; 4 Fast model)"- the nearest subject in English. The `take_item{item}` tool is just what is in this line. After the line, the body lifts the object; the companion then goes back to the hero.

**Follow-up without time.** Before v22 `follow` ended itself in 10 minutes (`timeout`): 2026-10-14 Cavalorne threw the hero in exactly after 10 minutes. The companion is now on until the server stops it; term only if given `timeout_ms`.

**Debugging** (`-devmode`): `debug player_drop` (`item`) — heroes throw an object like their keys; if not, you get it first. e2e `SCENARIO=ground`: Cavalorne sees the abandoned letter, picks it up at the word "take" and again goes after the hero.

## The look in the picture (v27)

`snapshot.npc.gaze` — whom NPC now he's looking at the symbol NPC, `PLAYER` or `null`. The source is the same as the head in the engine (`Npc::gazeTarget`), in seniority:
1. who is talking to (`setTalkPartner`): `say` 's `to` (v15) line puts him both, `AI_Output` puts him both;
2. whom did you tell me to look at (`AI_LookAtNpc`); point-blank — `null`;
3.  NPC: the hero came, got the weapon, the fight.

The server is only reading the field in e2e `group` (step B4 [npc-tools.md](npc-tools.md#a-few-conversations))Cavalorne and Brago, turning to each other, look at each other.

## Chests NPC (v28)

Bridge: [npcchests.cpp](../Jivat/ai_bridge/npcchests.cpp), [npccontroller.cpp](../Jivat/ai_bridge/npccontroller.cpp); server: [chests.py](../server/src/gothic_ai/chests.py). Why and how the server uses it — [npc-tools.md](npc-tools.md#chests).

**`npc_chests {req, npc}`** → `result.value`: the chests that NPC can consider its own are the closest to the first.

| Field | Purpose |
|---|---|
| `id` | name of the world (`CHEST_LOBART`), otherwise place: `MOB_<x>_<y>_<z>` |
| `why` | `owner` — NPC master-written; `key` — he has a key; `home` — no owner, the chest is 15 m from the point of its order |
| `pos`, `distance`, `waypoint` | where it costs, how much to NPC (cm), the nearest point of the path |
| `locked`, `key`, `has_key` | if the key is locked now, the key symbol, if the key is locked NPC |
| `items[]` | laying: `item`, `name`, `count` |
| `start[]` | the world that was put there (content of the ZEN; saveless) |

**Action `use_chest`** (`chest`, `take[{item,count}]`, `put[{item,count}]`):
1. NPC it is the closest point to the chest if it is further than 3 m;
2. opens the chest as if `AI_UseMob`;
3. he puts as much as he has and closes it.

The owner opens the locked chest without a key: the lock is removed only for the duration of the action. `action_result.detail`: shifted, `took=ITEM:N,…;put=ITEM:N,…`. The wrong chest NPC — `rejected`;  v47 takes someone else's only allow a single `steal` action with `deed:true` ([below](#things-npc-v47)).

**Debugging** (`-devmode`): `debug chest_take` (`chest`, `item`, `count`) — the hero removes things from the chest by the native way of transfer (`value`: how much). With v42, it's also a source `hero_deed`; script perceptions remain native.

## Hearing the hero's voice (v30)

`npc_roster.npcs[].heard` — how many centimeters does the hero's voice go up NPC. Counts the bridge, [npcobserver.cpp](../Jivat/ai_bridge/npcobserver.cpp):
1. There is nothing between the head of the hero and NPC  `distance`. The wall is not considered to be that which closes only a straight line: a pillar, a trunk of a tree. The bridge checks two more lines, on 40 cm on the sides.
2. Between them is a rock or a wall, the voice goes around the network of paths:
   - the nearest point of the path, which can be seen from the head of the hero (no further than 20 m);
   - net;
   - from the point seen from the head NPC.
3. A voice does not go through a stone. If the circumvention is longer than 100 m — `20000`.

The server takes `heard` (`RosterEntry.earshot`) instead of `distance` wherever it decides who heard the hero:
- whom he addresses (`talk.addressee`). He called by the name of the one who does not hear, and no one else gets the words;
- listener;
- who is in the conversation and who can put the word in;
- what companions hear the order. The order is shouted out: it is heard on the 70 m path, that is, in the open place for everyone in the roster (60 m).

Example, e2e `SCENARIO=hearing`:
- from the fire near the cave to the bandit at the stairs, the voice goes 60 m, in a straight line there 37 m;
- from the stairs to the fire of Brago in the cave - 62 m, in a straight 37 m: the cry "Cavalorn, follow me!" comes there, the conversation - no;
- from the aisle to Brago, the voice goes 32 m, in a straight line there 20 m.

## Hero squad (v30)

 `story_effect` `{"do": "party", "value": 1|0}` effect puts or removes NPC `AIV_PARTYMEMBER` – this is how scripts mark the companion in its dialogue (`DIA_ADDON_CAVALORN_HELFEN`). What it depends on in scripts:
- `ZS_Dead`  `ZS_Unconscious` gives the hero an experience (`level × XP_PER_VICTORY`) if the last hit is the hero or a member of the squad;
- the strikes of a member of the squad on the "hero - his fire" (`isFriendlyFire`).

The bridge ([storyworld.cpp](../Jivat/ai_bridge/storyworld.cpp)) now sends `hero_kill` and about killed by a member of the squad: they counted the order to kill.

The server ([orders.py](../server/src/gothic_ai/orders.py)) places a flag while NPC is walking with the hero (the purpose of the conversation is a companion, or is on his order), and takes pictures when he leaves. Removes only what he put himself: the mark that the companion dialogue put (Kavalorn in his quest, `vanilla.py`), will be removed by scripts. e2e `SCENARIO=companion`,  `party` and `xp` steps: Cavalorne beats bandit, hero gets 30 experience.

## Place map (v32)

For the reference of the places of the version 2 ([places.py](../server/src/gothic_ai/places.py)step M3 in [npc-tools.md](npc-tools.md)).

Debugging `waypoints` gives about each point three more fields:
- `conn` — names of points to which it connects the engine path network. There are no free points of connection;
- `room` — the engine sector under the dot, if it is in it (`S:BANCAVE01_OW_SURFACE_WASTELAND_04`). Sectors are near caves and premises: a point in the sector is under the roof;
- `roof` — how many of the five rays upwards (directly and under 35° on four sides) rest on a rock, roof or tree closer to 20 m. Trees also cover the sky: Cavalorne's fire has all five. The directory is therefore sector-based, and `roof` is only retained in the unloading.

In the photo, the hero `ahead` and `right`: directions forward from him and to the right, on the ground (`x`, `z`), unit length. The right side is checked with the camera, as is the `from_hero` of the visible (v18). The server says where the hero is: to the "left of the hero".

## Their script symbols (v33)

The 1 layer of director's characters ([director.md, stage 2](director.md#2-new-character)). In the engine, the registry of our script symbols (`OwnSymbols`, [ownsymbols.h](../Jivat/common/game/ownsymbols.h)):
- director's variables (`vars` of the director v29);
- NPC director – a copy of `DIR_…` with its own character, class and template initialization code.

Save keeps the registry on the record `game/symbols`. When downloading, the registry starts before the world, so NPC saves find their symbols by index.

For the NPC server, the director is a regular NPC, his id is the name of the symbol. It is available in `story_state`, `story_people`, `story_nearby` and debugging.  `story_state.symbols` looks like him `npc`. `vars` it works like v29, only variables are now entered through the registry.

**Debugging:** `own_npc`:
-  `npc` is the name of the symbol, `DIR_…`; `like` — scripted NPC-pattern; `waypoint`  `distance` (by default 300 cm in front of the hero);
-  `value` — `{npc, index, name}`: name, symbol index and name in the game;
- failure with a reason if the name is taken, the pattern is not NPC scripts or there is no space under the symbol.

The True Character Command (`story_npc`) is a layer 2.

## Director's character (v34)

The 2 layer of director's characters ([director.md, stage 2](director.md#2-new-character)). The character makes a bridge ([storycast.cpp](../Jivat/ai_bridge/storycast.cpp)), checks and stores the server ([cast.py](../server/src/gothic_ai/cast.py)).

**Server → game: `story_npc`** (`req`; reply `result`). Fields of description (`NpcSpec`):
- `npc` — id character `DIR_NPC_…`;
- `like` — NPC the scripts, according to which it is made. From the template he gets class, body, fight and feelings;
- `at` — point where it appears;
- `name` — name;
- `guild` — guild, constant `GIL_*`; without her, the template guild;
- `look` — appearance through `B_SetNpcVisual` scripts: `gender` (`MALE`, `FEMALE`), `head` (`Hum_Head_Pony`), `face` (`FACE_N_NORMAL05`), `skin` (`BODYTEX_N`), `armor` Clothing. The pattern's clothes are taken off and gone;
- `items` — `[{item, count}]`: super pattern-work;
- `routine` — `[{start, end, state, waypoint}]`: schedule patterning. Time `ЧЧ:ММ`, state `ZS_*`.

Answer `value` — `{npc, state, index}`:
- `made` — done;
- `there`, `dead`, `absent` — the save remembers it and nothing changes. He is in the world, dead or not.

The bridge first checks the entire description, and then makes sure that the half-made NPC does not remain in the save. If the description is wrong, a refusal with a reason comes. NPC, the body that the template code didn't give the body, it doesn't get into the world.

**The branch log.** The server writes the character to a log of a branch next to the edits of the graph (`{"op": "npc", "spec": …}` in the graph [story.py](../server/src/gothic_ai/story.py)). In each session, he sends the characters of the branch before the edits of the graph: the graph's dialogues call them. Downloading a save made before the character returns the wicket without it.

**Server checks** (`cast.problems`):
- template - nameless peasant, town dweller or mercenary (`BAU_*_BAUER`, `VLK_*_BUERGER(IN)`, `SLD_*_SOELDNER`);
- nameless faces (`FACE_*_NORMAL<n>` and regular female), heads, skin and clothing from lists;
- things, constants and states are in the game;
- the schedule takes exactly one day, without holes and overlaps;
- gold is no more than 1000, and there is no more than 100.

## Director's Triggers (v35)

The 1 layer of the director's events ([director.md, stage 3](director.md#3-events-and-chains)). Trigger - Event, Condition and Program. Counts its bridge ([storytriggers.cpp](../Jivat/ai_bridge/storytriggers.cpp)), with and without a server. Programs and trigger conditions are executed in the same place as the director’s dialogues ([storyruntime.cpp](../Jivat/ai_bridge/storyruntime.cpp)). The server builds triggers through [triggers.py](../server/src/gothic_ai/triggers.py).

**Operation `trigger` in `graph_patch`:**

| Field | Purpose |
|---|---|
| `id` | name `DIR_…`; that's the name of his counter |
| `on` | event: `state`, `death`, `dialog` |
| `npc` | `state`: who will be `self` (without him is a hero); `death`: death; `dialog`: dialogue-mate. Without him, anyone |
| `node` | `dialog`: what dialogue or response, vanilla or director. Without him, anyone |
| `when` | condition count; without him, always |
| `steps` | program steps like `program` (v23), without `choice`, and `clear_choices`. Empty – the trigger only counts. `null` removes the trigger |
| `repeat` | run off; defaultingly |
| `world` | the world (`NEWWORLD.ZEN`) where he lives; without him, any |

**Events:**
- `state` — this condition is considered 4 once per second. `self` — `npc` or hero, `other` is a hero. NPC, which is not in the world, is not considered;
- `death` —  `self` is dead, `other` is a killer if there is one. Death Bridge Seeks Twice a Second, Dead of a Busy World Is No New;
- `dialog` — dialog or answer option worked (like `dialog_chosen`): `self` — NPC, `other` - hero.

**Counter.** Each trigger has a director’s variable with his name: how many times he worked. It is opened by the register of characters (v33) with a value of 0, and the save save saves it.
- The one-time is triggered as long as the condition is correct and the counter is equal 0. After downloading the save where it worked, he is silent.
- Repeated is triggered when the condition becomes correct. What was true at the moment when it was set or loaded the world is not considered a transition.
- Conditions and programs read the counter as a variable: `[">=", ["var", id], ["int", 1]]` is "worked.".
- The meter is growing to the program. The program that fell in the middle does not repeat itself: what happened before the error was done.

The bridge checks the trigger when receiving the same as the director's programs: names, number of arguments, writing only in variables. If the world is not yet, when the trigger is first considered. `node` is only `dialog`.

**Game → server: `trigger_fired`** (`id`, `count`, `npc`, `other`, `error?`): trigger worked. `count` —  `npc` and `other` are the symbols of `self` and `other` of its program (no, no), `error` - why the program stopped. The server writes the fact of the chronicle `triggered`. Messages without communication with the server are lost, and the truth is in the save counters: they are read by the server `story_state`.

**Debugging** `triggers` (`-devmode`): `value` — `[{id, on, npc, node, repeat, count, holds, broken?}]`. `holds` —  `state` condition now (`null` – not counted or not `state`), `broken` – why the trigger can not work in this world.

Server console: `triggers`.  Marvin: `ai status` Console Shows Triggers.

## Console Marvin

 `-devmode` key is needed, the console opens on F2.

```
ai status
ai attach <npc>
ai detach [npc]
ai follow <npc>    # goes with the hero as by the order of the server; attach first
ai stop <npc>
ai dialogs <npc>
ai skip <npc>      # its important dialogs count as told: it does not stop the hero
```


## Physical noise (v36)

The engine transmits the heard physical shock to a free person as `npc_event` with `kind: noise`:

```json
{"type":"npc_event","npc":"Vlk_408_Coragon","kind":"noise","at":[100,20,300],"place":"NW_CITY_TAVERN_01","loudness":0.54,"source":"table","distance":502}
```

`at` — centimetre-point; `place` — the nearest waynet point that the server translates into a place name from an existing place book. `loudness` — source volume from 0 to 1, `source` – What hit (`table`, `barrel`, `cup`, `body` and other items,) `distance` – from listener to impact in centimeters. Range and walls check existing physical hearing engine. The `loudness < 0.35` strikes are not transmitted by the bridge; one-on-one NPC not more than one `noise` for 10 s NPC in dialogue, combat, under control, unconscious and animals excluded.

`other`  `other_name` is missing if NPC did not see the culprit through `canSeeNpc` at the time of impact **sound-to-sound**. The server keeps the unknown culprit unknown; the old default `PLAYER` is valid only for other types of events.

The decider chooses to continue, look at the noise (the engine has already turned NPC), go check, call the guard or say a phrase. `npc_act` with `action: investigate`, `args: {"at":[100,20,300],"ms":5000}` leads NPC closer to 140 cm gives you a look (`ms` limited to 2–8 s) and returns to the routine. Total limit: 45 s, including unavailable point. Ending reports `npc_idle` with `act` equal to `id` receipt `npc_act_result` (`action: investigate`). The usual reactions to the hero await the completion of the place check: `player_near`, greeting, look and remark do not cancel the hike. After returning to routine, the scheduler re-solves the delayed reaction if the hero is still nearby (for `player_near` - no further than 7 m). Fight, damage, threat, perceived crime, body discovery, dialogue with hero or control capture interrupt the verification see below (`reason: interrupted` or `gone`). The old bridge may not be sent `npc_act_result.action`; field.

The server only sends `investigate` when `hello.protocol >= 36`. The old bridge continues to operate without new action and noise fields. Debugging `debug physics_noise` (`text` – command of the existing test bench of the tavern) is available only from the `-devmode`.

## Traces in perception (v37)

`npc_view` each species in `npc_views` contains `traces`: up to six closest visible traces within 15 m and range of senses NPC. Visibility is checked through `canRayHitPoint`; wall-cover.

```json
{"id":"NEWWORLD.ZEN:vob:42","kind":"tilted","name":"стол","waypoint":"NW_CITY_TAVERN_01","distance":210,"hero_cm":300,"from_hero":"left","age":5}
```

`id` stable through save and load; `kind` — `arrow` (arrow in a wall, door or moving thing,) `moved` (thing shifted from the original place by more than 50 cm), `tilted` (tilted more than a tilt 30°). `name` —  `waypoint` is the closest point to the trail, waynet, `distance` is the centimeters of the trail NPC; `hero_cm`  `from_hero` is a place for the hero, as in objects with v22. `age` — footprint age in game minutes; `null` the old ones that did not have the time of their appearance. The culprit is not in the tracks: his exact time of appearance is saved only by the engine in versions of `/movable-vobs`, `/stuck-arrows` and `/destruction-vobs` records, which also read old records.

The server uses traces only when `hello.protocol >= 37`; the lack of `traces` at the old bridge means an empty list. In the picture of the world, the line "Traces: ..." appears, and the first observation with game time and place is stored in the block "What did you see yourself" by the line `В…`. Existing `catch_lie` takes the line shown as evidence; observing the state of a thing does not, by itself, tell us who touched it.

 `npc_event noise` with v37 has an optional `time` – minutes from the start of the first game day, like the first game day `npc_view.time`. The noise heard is stored separately as "heard the rumble at ..."; the v36 Bridge uses the last known game time.  `debug physics_traces` debugging is only available with `-devmode` and serves as a track test bench.

### The wreckage (v40)

With v40, the trail has a `broken`: `name` immediately describes the "remains - block"fragments, barrel"debris, broken fence". Place of trace – where the thing stood, `age` is considered from the moment of failure. The time of failure and the culprit are saved only in the engine and save; the bridge does not pass the culprit. Old saves without time break `age: null` ("duration unknown").

```json
{"id":"NEWWORLD.ZEN:vob:42","kind":"broken","name":"сломанный забор","waypoint":"NW_FARM1_OUT_02","distance":210,"age":2}
```

The server uses `broken` only when `hello.protocol >= 40`.  v37–39 bridges continue to transmit the same types of tracks; there are no traces of older bridges. The wreckage falls into the line "Traces: ..." of the world picture and in "Traces that you saw" by the line `В…`; the memory stores the time and place of the first observation and the date of failure at (that time including unknown). This line is taken by `catch_lie`, for example, against the words "this fence has been broken since spring", when NPC saw fresh debris. The trail itself does not tell who broke the thing.

### Body's like a mark (v58)

With v58, a dead person (guild smaller than `GIL_SEPERATOR_HUM`) is a species trace `body`; the monsters are not the ones behind them. The fields are the same as the other tracks, plus `npc` is a symbol of the dead instance, like `id` in the silk `look`. `id` — `<мир>:body:<n>`: the number gives the world at death, it's not reused and it's the same before and after the save. `name` — "the"body: whose it is, the server recognizes by `npc` from `look` same-species. `age` — playtime minutes since death; `null` squirrel-bodies. No culprit on the trail.

```json
{"id":"NEWWORLD.ZEN:body:3","kind":"body","name":"тело","npc":"BAU_954_MALETH","waypoint":"NW_FARM1_OUT_02","distance":250,"age":12}
```

The engine gives `body` at `[GAME] body_traces=1` (default) to any peer as if it were a `broken`; the server only takes into account the `hello.protocol >= 58`. No new reports. First observation of `body` NPC trail - find (`found_traces.py`, shutdown `--no-found-traces`):

-  `trace_found` scheduler internal stimulus: visible, non-urgent, once-paired NPC-track ( `TRACE:<id>:body` memory key), with location, age of death and what the finder saw; in other words, call the guard;
- the track line in "Traces You Saw": whose body is where, "death about N mins before" and "somebody got killed here.";
- chest Rule Suspicion: The finder remembers who he saw in the same place in the book of places within ±30 game minutes of the time of death `npc_view.time − age`. The hero is the `crime_suspected` fact, the people are `npc_crime_suspected`, both with `crime: "murder"`, `body`, `trace`, `died`, `place`, and `sighting`. Without `age`, without a place, with his own `crime_seen` of this murder or if the finder saw the victim alive there no earlier than behind 5 playing minutes before death ("you were here when he died"), as well as the dead, who found other bodies and animals are not suspected; without suspects in the line, "Who did it, you don't know.". Suspicion is solved on the first view found with `time` more than a game minute of discovery and is noted by the fact `trace_judged`; species on request are also considered, types of the same minute wait. Without `time`, the following type is solved after downloading. [Guarantee of order](crime.md#how-it-works-now) it follows from the existing order of clocks, without waiting for real time.

The memory of the find and suspicion live in the save branch: after loading, the same body is not re-entered.

### Time for words (v62)

`say_audio.words` — optional `[[word, start, end], ...]` array or `null`. `word` — word-index `say.text.split()` zero; `start`  `end`: seconds from the start of the sound of the entire line, rounded to three characters after the point. Words may come later than their sound, merge on the index. The separately obtained tags fall into the next `say_audio` of the same line; after the last audio piece, the server sends them to `say_audio` with an empty `data` before the end of the video `say_end`. At full `say.audio`, the same track is in the `say.words`. Missing field and `null` mean no labels; older messages remain acceptable.

TTS-service request Inworld `timestampType: "WORD"`, `timestampTransportStrategy: "ASYNC"` ([documentation](https://docs.inworld.ai/tts/capabilities/timestamps)). The beginnings and ends are already counted from the beginning of the line. The service skips tokens without letters and numbers and transmits sound with tags or individual late tags: `{"type":"audio","id":"...","data":"<base64 PCM>","words":[["слово",0.0,0.3]]}`. `data` message-bar tagged; it does not add sound or change the time of the first audio. Pieces without tags remain binary PCM; `start`  `done` retains the same format. At different lengths of word arrays, beginnings and ends, the service writes warning and misses the labels of this piece, saving the sound. The server consistently matches words to `say.text`: lower case, only letters and numbers, without permutations; disparate words from both sides are allowed.  `style` instructions are sent separately from text. Providers without tags have no tracks; `fake` distributes words by fractions of symbols in the duration of its sound. The engine’s track is added separately.

### Face by sound (v63)

**Server → game: `say_face`** (`npc`, `line`, `fps`, `shapes`, `data`, `emotion?`) —  `line`'s face track, counted from its sound ([step 10 of the headplan](../reports/content/2026-11-hero-head/engine-plan.md#10-face-in-full-sound-after-step-7)).

- `fps` — 30;  0 is the first countdown of the line sound, the i frame is the i/fps time with.
- `shapes` — form names ARKit, 52, in order of solver Audio2Face; tongue weight is not transmitted.
- `data` — base64 bytes: frames in a row, in the frame - byte per form in order `shapes`; weight = byte/255. Bytes are exactly frames × shapes.
- `emotion` — the name of the name given to the `anger:0.8,disgust:0.4` (names Audio2Face v3.0: amazement, anger, cheekiness, disgust, fear, grief, joy, outofbreath, pain, sadness). No field - neutral.

```json
{"type":"say_face","npc":"NONE_100_XARDAS","line":"AIB_7","fps":30,"shapes":["eyeBlinkLeft","…","tongueOut"],"data":"AAAA…","emotion":"joy:0.6"}
```

 `say_face` comes after `say` of its line and before its first line `say_audio`; with full `say.audio`, immediately after `say`. The track line waits for all its sound from TTS and the track, then goes away entirely: `say`, `say_face`, all `say_audio` with v62 word tags in the same order, `say_end`. The queue of lines and their order formerly. No `say_face` - the face is still on the way.

The track gets answers, lines on the go (`overlay`), NPC dialogue scenes with each other and the director's lines (`line_voice`). Without track, as before: fast reactions (`filler`) – their meaning in speed – and lines of the original (`DIA_*`), which have the sound of the player.

The server considers the track to be `gothic-a2f` ([`a2f-service/`](../a2f-service/README.md)): `POST /v1/face?rate=<Гц>[&emotion=<метка>]`, body – PCM s16le mono of the entire line. Emotion – from `say.mood` on the settings table:

| `mood` | `emotion` |
|---|---|
| `friendly` | `joy:0.6` |
| `angry` | `anger:0.8` |
| `hostile` | `anger:0.8,disgust:0.4` |
| `afraid` | `fear:0.8` |
| `pain` | `pain:0.8` |
| `neutral`, without `mood` | — |

Refusal costs nothing to the line: service is not available, the answer did not come beyond the threshold of the line, HTTP error, wrong track, sound longer than 30 c - the line goes without a line `say_face`. Threshold: `--a2f-timeout` + `--a2f-timeout-per-s` × sound length, default 1,0 with + 0,2 with per second of sound 9 with waiting for 2,8 c, 30 c, 7 c. The service counts about 0,095 with per second of sound the line in the queue after another is waiting for her (README `a2f-service`: 9 c - 0,85 c, the second request - 1,75 c); 1,0 c - net reserve. Warning to the server log - no more than once per minute. After unavailability – the connection did not open, 5xx or no response beyond the line threshold – the service does not ask for 30 c, lines at this time do not wait.

Server configuration (`gothic-ai serve`):

| Flag | Circumstances | Default | What it does |
|---|---|---|---|
| `--a2f service\|fake\|off` | `GOTHIC_A2F` | `service` | track path: service, `fake` or off |
| `--a2f-url` | `GOTHIC_A2F_URL` |  `--decider-url` host, port 47839 | address `gothic-a2f`; without it and without decider `service` is turned off |
| `--a2f-timeout` | — | 1,0 | the waiting line for the network and the queue, with |
| `--a2f-timeout-per-s` | — | 0,2 | and so much for a second of the sound of the line |
| `--a2f-emotion MOOD=LABEL` | — | table | table-line; blank-mark - neutral |

Launcher takes them from `settings.toml`: `tts.a2f`, `tts.a2f_url` (from `.env` — `GOTHIC_A2F_URL`), `tts.a2f_timeout`, `tts.a2f_timeout_per_s`,  `tts.a2f_emotions` (table the launcher rejects a bad entry when downloading settings according to the same rules as the server). No voiceover (`--no-tts`) tracks.

`fake` — track without network for tests and e2e (`A2F=fake` in `scripts/e2e.sh` by default): deterministic, `jawOpen` by volume of each frame, other forms 0; format and order.

The bridge takes apart `say_face` (`LineCues::readFace`) and gives the track to the head of the `line` speaker, in any order with her voice; the broken track is `Log::e`, the line goes without it. The head with its `FaceRig` and `speech_face` section leads the entire face along the track, aligned with the sound played; the original head of the track does not use the. Disable switch — `JIVAT_SPEECH_FACE=0` ([`own-content-characters.md`](own-content-characters.md)).

### Blood is a mark (v60)

With v60, blood spots on the ground and walls (`[GAME] blood=1`, rules - `common/world/bloodstains.h`) - trace of the species `blood`. Evidence - blood of people, animals, meat bug and zombies; golem-crumb stone-crumb - No. Spots within 200 cm from each other (single link) – one group and one track. `id` — `<мир>:blood:<n>`, where `n` is the number of the oldest spot in the group: the spot numbers are not reused and are saved in the save. Position and points of view - from the largest spot: the center and four points at the edge of the radius, raised by 5 cm in normal. `name` — "blood" or "pool of blood" if there is a puddle in the group. `age` — playing minutes from the freshest spot of the group. The group with the puddle of the body, which still lies in the world, is not followed: the body is already evidence (`body`), the second find is not.  15 m window and visibility check - like the rest of the tracks. The culprit is not in the trail: the engine does not record whose blood it is.

```json
{"id":"NEWWORLD.ZEN:blood:12","kind":"blood","name":"кровь","waypoint":"NW_FARM1_OUT_02","distance":300,"age":4}
```

The engine gives `blood` at `[GAME] blood=1` (default) to any peer; the server only takes into account the `hello.protocol >= 60`. No new reports. First observation – finding, as in the body (`found_traces.py`, switching off `--no-found-traces`):

-  `trace_found` stimulus with its own words (`source: "blood"`): "found blood on the ground ... someone was injured here, he said";
- line of footprint: "blood; where; shed about N minutes before and "someone was injured here.";
- suspicion according to the Chest Rule: who the finder saw in the same place of the book of places within ±30 game minutes from the appearance of the freshest spot `npc_view.time − age`. Hero `crime_suspected`, people `npc_crime_suspected`, both with `crime: "attack"`, `trace`, `bled`, `place`, and `sighting`. Unsuspected by the finder and traces. Without `age`, without a place, or if the finder saw the attack or murder in the same place within ±30 minutes, there is no suspicion of a suspect; without suspects, who "and whom you don't know".

 `debug blood` debugging ( `-devmode` only) puts a stain on the ground: `waypoint`,  `distance` cm (by default 300) before NPC `near` or under dead `npc` - a puddle of his body; `kind` — `pool` or `splash`, `radius` - cm. Answer `value: {id}`. Same thing on the console: Marvin `blood <waypoint> [pool|splash] [radius_cm]`.

## Hero affairs (v42)

`hero_deed` reports the initial data of actions, including actions without witnesses. Server
([crimes.py](../server/src/gothic_ai/crimes.py)) decides by Vanilla Rules whether to write a crime.
Former `npc_event` keep working;  v44 reaction to some of the perceptions of the hero
first go to the server rules ([below](#witness-reaction-v44)).

| Fields | Value |
|---|---|
| `id`, `kind` | id act; `take_item`, `use_mob`, `attack`, `murder`, `pickpocket` |
| `item`, `count`, `item_dropped` | instance things, number, engine flag about the discarded thing |
| `owner`, `owner_guild` | NPC-proprietor and her guild; `owner_npc_guild`, `owner_npctype` —  NPC data to determine the community |
| `room`, `room_owner`, `room_guild` | room portal, NPC by the name of the portal, guild `World::guildOfRoom`; `room_owner_guild`, `room_owner_npctype` — proprietorship |
| `chest`, `chest_owner`, `chest_guild` | id the chest, its real owner and the guild of ZEN; `chest_owner_guild`, `chest_owner_npctype` — proprietorship |
| `victim`, `victim_guild`, `victim_npctype` | id victims and communities; name instead of id is not used |
| `victim_is_monster`, `victim_is_sheep`, `victim_tough_guy` | monster flag (for murder, any non-human including orcs), protected animal group and its exemption (Gothic uses `AIV_ToughGuy` for bought sheep). For other victims the last flag retains its original meaning. On murder, only Gothic or unidentified clients without the sheep flag use guild 18 as a fallback. These clients retain the guild >16 exclusion for non-sheep kills because older bridges sent both flags false for orcs. |
| `victim_in_fight`, `victim_enemy`, `victim_started_fight`, `hero_guild` | battle context before reaction to the punch, attitude and guild of the hero |
| `position{x,y,z}`, `waypoint`, `day`, `hour`, `minute` | hero's place in centimeters, closest point of the way, game time |
| `witnesses[]` | id NPC, who passed the native perceptual delivery checks; list may be empty |
| `witnesses_metadata[]` | `{npc,guild,npctype}` same witnesses, for the sheep community by the rules of vanilla |
| `inventory_before[]`, `inventory_after[]` | pickpocket only: Complete `{item,count}` hero inventory before and after native function |
| `picked_pocket_before`, `picked_pocket_after`, `caught` | `AIV_PLAYERHASPICKEDMYPOCKET` pre-/after-subject; `caught` —  `AIV_ATTACKREASON == AR_Theft` after the function |

Unknown NPC Owner – An Empty Line, An Unknown Guild — `-1`; `GIL_NONE=0`,
`GIL_PUBLIC=15`. The owner is not inferred from the proximity of NPC, key or routine: these signs
uses `npc_chests` to know NPC, but they don't prove a crime.

Lifting things is related to `ASSESSTHEFT`, working with the chest - with `ASSESSUSEMOB`, hitting —
 `ASSESSDAMAGE`/`ASSESSOTHERSDAMAGE`, death and finishing `ASSESSMURDER`.
Witnesses are gathered from the delivery of a particular perception, not from a list of all NPC radius.
Successful pickpocketing – `theft` without witnesses; when caught, the witness is the victim.
Inventory gains confirm success even with old `AR_Theft` from previous case.
The simple opening of someone else’s chest has `item:""`, `count:0`: this is the initial action without the fact
`crime`. Theft is recorded when carrying the item; the discovery and capture do not create two crimes.

Vanilla does not store a NPC host: a stranger’s – `GIL_SHEEP` without `AIV_ToughGuy`,
heroes with this flag. The owner remains empty; community is taken from a witness,
like `B_AssessMurder`/`B_MemorizePlayerCrime`. Without a witness and owner's data, the community is unknown.

The Chronicle writes `crime{id,kind,victim,owner,community,item,count,place,waypoint,day,hour,minute,witnesses}`
with four types of `theft`, `attack`, `murder`, `sheep`, then `crime_seen{npc,crime}` for each
witness. Facts are saved with the chronicle branch; `--no-crimes` shuts down the recording, console `crimes`
shows cases, witnesses and communities with their petsmasters.

Debugging (`-devmode`): `npc_drop {npc,item,count}` is the native throwaway of a NPC thing with its owner;
`spawn_item {item,count,distance}` — nothing; `player_hit {npc}` — heroic punch
damageway. The `crimes` script uses these commands to prepare and execute actions.

## Things NPC (v47)

`npc_deed` it uses all `hero_deed` fields and adds `culprit` (id NPC),
`culprit_guild`, `culprit_npctype`. Picture of the owners, room, chest, victim,
time and place in common with the hero's affairs. Only cases started by the team are reported
 `deed:true` servers: NPC vanilla combat and return combat without marking a new case
do not. Let's say we have an empty list of witnesses.

Commands `npc_act`:

- `action:"steal", args:{chest:"CHEST_LOBART", what:"ITMI_SILVERCUP", count:1, deed:true}` —
  native walking on waynet to the chest, opening, transferring things and closing. It's separate
  doorway; the usual `use_chest` keeps the owner's check on the owner.
- `action:"steal", args:{item:"ITMI_SILVERCUP", count:1, deed:true}` — praxis
  world and native uplift.  `item` also allows `what` as the name of a thing.
- `action:"fight", args:{npc:"BAU_952_VINO", reason:"AR_NONE", deed:true}` — battle
  NPC and one `attack` case on the first damage he did. `deed:true` include
  non-fatal outcome: `AR_NONE` regardless of the cause transmitted, damage limitation
  loss of consciousness and prohibition of execution. Defender gets `deed:false, nonlethal:true`
  with the same limitations and without a new case. A normal fight without these marks
  behavior and processing of `reason`.

Labeled non-death combat limited to 120 s At the end of the term, the bridge completes
only the original tracked state with the original target without interrupting the new fight.
`npc_idle.detail` specifies the outcome: `target_down`, `target_dead`, `defender_down`, or
`defender_dead`. The couple's protection from killing is effective until both are restored
participants and the exit of both.

 `kind` — `take_item`, including transfer from the chest. A simple discovery
no case: `npc_deed` is sent at the time of transfer.
Completion of `steal` informs `npc_idle` after
native animation and chest closure.
Before transfer, `steal` requires the culprit's `AiNormal`, otherwise `npc_idle{reason:"failed", detail:"left_simulation"}` ends without transfer;  `fight.deed` is only recorded with `AiNormal` of both fighters.

Vanilla doesn't deliver NPC theft to scripts. The bridge is shooting witnesses at the same gate,
what is perception: a person (`guild < GIL_SEPERATOR_HUM`) with the processor turned on
`ASSESSTHEFT` for theft or `ASSESSOTHERSDAMAGE` for attack (`hasPerc`), common
 NPC (`AiNormal`) processing, native state has already begun or not set, range of the corresponding
perception `canSeeNpc`. NPC not sleeping, not lying down, not unconscious or busy
side-fight. An old combat target without active combat does not exclude it. Guilty,
victim and hero excluded. Scripts of perception of theft with NPC-culprit do not receive.
For an attack, range is measured from the victim, as in native passive delivery,
 `canSeeNpc` checks the visibility of the culprit.
For impact, the shot is taken on the first damage; native reactions
`ASSESSOTHERSDAMAGE` persist.  `threat_control.deeds` retention does not apply here.

The server ([npc_crimes.py](../server/src/gothic_ai/npc_crimes.py)) classifies the other person by
to a different owner than the culprit and writes `npc_crime{culprit,kind,…}` with views
`theft` and `attack`, then `npc_crime_seen{npc,crime}`. The community is determined by the owner and
heroic. Facts are separated from `crime` and `crime_seen` hero; law,
the memory of vanilla and other readers do not change. `npc_crime_seen` separate
knowledge and hearing of the perpetrator through `SOURCES`.

Before the recording of witnesses, the server cuts off known non-humans in the guild.
Before the voice response, he again requires a confirmed person: for the old ones
messages without metadata check known data, then the guild in the VM. If
it cannot be checked, SVM is not sent. This is true for `say_svm` and for `svm`
inside `fight`; the filter is not name dependent NPC.

The protection of the stolen gets a separate result
`npc_crime_defense{crime,culprit,fighter,act,outcome,reason,item,count,returned}`.
`outcome`: `reclaimed`, `defender_down`, `defender_dead`, `culprit_dead`, `ended`,
`timeout`, `no_goods`, `resolved_elsewhere` or `unavailable`; `reason` specify
cause. `count` —  `returned` – the amount actually returned.
The server limits 180 surveillance with leaving a margin for native combat completion
and receipt. The transfer itself is stored in `npc_crime_restitution`. A confirmed return is required
precision of the action (`npc_idle.detail:target_down` or current native state),
the living participants and the thief's thing;  `done` without losing consciousness is not enough.
When loading or closing, the incomplete observer is canceled without final fact
new-line. The saved results are restored from the chronicle, a repetition of one case,
the player and the action are not duplicated; old unfinished battles are not tracked again.

`storyguard` checks the harm commands before sending: story NPC, posts, escort
scripts and mission items protected; denial contains a cause. For theft
`story_state{deed_target:{npc,chest?|item?,what?,count?}}` read out
same search as the team: `deed_target{owner,item,count,mission,owner_state,error?}`.
The server links the command to the verified `expected_owner` and `expected_item`;
change of owner before transfer rejects action. `--no-npc-crimes`
 `--no-crimes` rejects harm commands and does not record `npc_deed`. Motives NPC,
the law and the law to the culprit at the meeting remain the next layer.

## Witness reaction (v44)

`threat_control` receives an independent flag `deeds`: `{"type":"threat_control","hold":false,"deeds":true}`
holds the hero’s deeds, leaving threats from others to scripts. `hold` still include
behavioral model for threats. The missing field does not change its flag; break-of-coup
both flags are dropped. The server includes `deeds` for crimes, including
behaviorless;  `--no-crimes` flag does not include.

Bridge holds `ASSESSTHEFT`, `ASSESSOTHERSDAMAGE` from hero by man,
`ASSESSMURDER` human-sheep. You need the original `HeroDeed` and native
perception delivery: the witness is not a hero, alive, unconscious, in conversation or in the presence of a witness
in combat, not captured by another owner, is within 30 m of the hero.
`ASSESSDAMAGE`  NPC itself remains with scripts: they lead his self-defense.
`DRAWWEAPON`  `ASSESSTHREAT` remains in scripts: these are warnings about weapons,
not established cases, and their sequence depends on the native states NPC.
In v44, the entrance to the house, opening the chest and pickpocketing did not change with this retention.
With v46 held and the entrance to the house ([below](#meeting-at-home-v46)); chests and pocket-boxes
theft remains the same.

 `perception_held` requires `other:"PLAYER"`, `deed` (exactly the same id,
what's in `hero_deed.id`)  `kind`: `theft`, `attack`, `murder`, `sheep`. Id stand out
when capturing the original `HeroDeed`, before the delivery of perceptions. The key to replays is the witness
 id case; different thefts or punches don't inherit the old verdict for the NPC/hero couple.

Witness added to `HeroDeed.witnesses` **up to** retention. After rounding everyone
send-out `hero_deed`;  `perception_held` may come sooner than that
in the same tic of the world. The server waits for a related case only within the common window
0,6 s If the case is not established, the role is unclear or NPC is occupied, the answer is — `scripts`.
Each server sends exactly one hold `hold_verdict`. For the cause `server`
allowed without action: the witness is silent and retains knowledge `seen`.
 `releaseHeld` reissue does not carry `HeroDeed` and does not duplicate a witness; stealing
it restores the native `ITEM` of the original thing before calling the script.

`npc_act{action:"fight",args:{npc:"PLAYER",reason:"AR_THEFT"}}` cause
battle-fight. Bridge checks `AR_*` constant, `AIV_ATTACKREASON` writes, for hero
 `AIV_LASTPLAYERAR` also resets `AIV_LASTFIGHTAGAINSTPLAYER` into `FIGHT_CANCEL`
and `AIV_LASTFIGHTCOMMENT` to zero, like `B_Attack`.  `B_Attack` itself is not called:
 `B_MemorizePlayerCrime` would re-record memory and counters. `AR_THEFT`
 `AR_SHEEPKILLER` is fighting before it falls; `AR_HUMANMURDEREDHUMAN` guard
lets you kill the killer. Without `reason`, the previous path remains `fight`.
Home search after victory takes gold, weapons from the ground and some quest items,
it does not return the stolen item; returns to the server.

In `story_people` response, a person has `home_room`: the native sex sector at the point
 `ZS_GOTOBED` (this is how `TA_Sleep` works) or `ZS_SLEEP`. Sector is taking over
downward `Npc::portalName`; if the bed is closed, it is used
room BSP. If both sources don't give room, the field is empty. The server can
determine the common house on the existing `PlaceBook` card for these real points
sleep, just for the place `kind:house`; dot name prefixes are not guessed.

`story_effect{npc:…,effects:[{do:"crime_memory",value:0..4,day:…}]}` project
personal knowledge of NPC in `AIV_NPCSAWPLAYERCOMMIT` and `AIV_NPCSAWPLAYERCOMMITDAY`;
 `AIV_CRIMEABSOLUTIONLEVEL` level is consistent with native `B_GetCurrentAbsolutionLevel`.
Zero takes away memory. Source – Active knowledge of `Crimes.known`, including its withdrawal
after silence, forgiveness and absolution of the law. Reader list and limitations —
in [crime.md](crime.md).

## Meeting at home (v46)

 `threat_control.deeds:true` free live NPC out of conversation and combat
also `ASSESSENTERROOM` from the hero. Comes the usual `perception_held` with
`kind:"enter_room"`,  `deed`: Entry is not a new crime. Rule
checks the already known theft, the real NPC house, the common room and the visibility of the hero.
Unknown, unconfirmed and unconfirmed cases are returning `scripts`.

As in v44, `hold_verdict.to:"server"` is permissible without body capture:
 SVM warning and time to leave is already the solution. The room has a separate
hold-key. Cash only shares repetitions during uncompleted 600 ms;
after the verdict, the new entry is checked again, including the transactions and the exit of the hero.
Common threats and cache of individual cases unchanged. Deadline, disconnect and
the lack of solutions returns native perception to scripts.

`npc_event enter_room` it keeps coming in as context. When on
crime planner does not decide the reaction to it model. `--no-crimes`
does not include retention of cases and rooms; their perceptions are vanilla again.

## modkit (v66)

Projection of active mods from `ModHost`/`ContentRegistry` to the AI server (`ai_bridge/modbridge.*` → `server/src/gothic_ai/modkit.py`, server switch `--no-mods`).  `GOTHIC_AI=0`: Quests, dialogue, reputation and mod crafting continue to work autonomously in the engine.

- `mod_catalog` (game → server at `world_loaded`, Connection and `mod reload` /change quest or reputation): `mods[{id, version}]`, `items[{id, name, description, value, damage_total, ai_tags}]`, `recipes[{id, title, station_scheme, outputs}]`, `quests[{id, title, status, summary, entries}]`, `factions[{id, name, reputation}]`, `facts[{fact_id, mod, scope, subject, text, tags, t}]`.
- `mod_fact` (game-server `tx:emit_fact`): `fact_id`, `mod`, `scope` (`"global"|"npc"|"faction"`), `subject`, `text`, `tags`, `t`. Server branching facts/quests/reputation on saves (`session` / `saved`).
- Fields in `snapshot`: Optional `canonical_id`, `uid`, `props` (`quality`, `durability`, `max_durability`, `temperature`, `unique`) and `ai_tags` on inventory items  `player.mod_items` - Mod objects and objects with dynamic properties of the hero.

## WorldPack (v68)

In `hello` message, the bridge conveys the context of active play and AI packages (`ai_bridge/modbridge.*` → `server/src/gothic_ai/worldpack.py`):

- `game_id` — identifier of a standalone game from `mod.json` (`kind: "game"`), or an empty string for the baseline Gothic II;
- `ai_pack` — the path to the `WorldPack` game catalog (`world.json`, `places.json`, `characters.json`, `lore.json`, `communities.json`, optional `story.json`), or an empty string;
- `ai_overlays` — list of `<mod>/ai/` directories of connected add-ons in deterministic loading order.

If `ai_pack` is specified (or the server is running with `--world-pack <dir>`), the server raises the session on top of the data of this world without the assumptions of Khorinis, `OU.BIN` and mandatory `story.json` (patch the Daedalus vanilla graph is disabled, and the dialogue, memory, chronicle, crime/community law on `communities.json`, `mod_catalog`/`mod_fact` and rollbacks on the save branches continue to work). When empty fields are used built-in profile Gothic II (`gamedata/`).
