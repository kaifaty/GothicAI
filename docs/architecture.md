# Engine, Mod Kit and games

The engine must stay independent of any game project. Our goal is to support any genre and let authors combine engine capabilities into new mechanics. Gothic II follows the same public SDK contract as a game built outside this repository.

## Who owns what?

| Layer | Responsibility | Example |
|---|---|---|
| 1. Engine and subsystems | Provide reusable mechanisms for rendering, physics, animation, audio, navigation, simulation, AI and saves. Keep project IDs, story decisions and balance out of these systems. | Detect a collision and measure its impulse. |
| 2. Mod Kit (SDK) | Expose mechanisms through documented components, data schemas, Luau APIs, events and tools. Define validation, permissions and lifecycle. | Deliver a collision event to a component on a placed object. |
| 3. Games and mods | Supply content and decide what events mean, which rules apply and how players see the result. | Collapse a particular fortress wall above a chosen threshold and advance a quest. |

The collision example illustrates ownership. Check the [API](../sdk/v4/api.md) before assuming a particular event exists. A subsystem must work without the consuming game installed. Keep conversion of original Gothic formats in the importer. Never add a private shortcut for `base_gothic` or branch on a package ID in a shared subsystem to implement a game rule.

## Where to make a change

Start at the game and move down only as far as necessary.

1. **Use the SDK.** For a Gothic add-on, start with [a mod](../mods/examples/ember_smithing/) and patch existing entities. For a port or original game, start with [empty_game](../mods/examples/empty_game/) and supply your own world. Try data, components and Luau together. Keep the mechanic in the package if these suffice.
2. **Extend the Mod Kit.** If the engine already has the information or operation, expose the smallest reusable hook, component, schema field or API. Document its contract, update relevant types or schemas and show a small consumer. For example, if physics already reports the impulse internally, only the public event may be missing.
3. **Extend the engine only when the subsystem itself lacks a capability.** Explain why an SDK change alone cannot work. [Open or reuse an issue and submit a linked PR](../CONTRIBUTING.md#propose-an-sdk-or-engine-change) for the reusable mechanism. Expose it through the SDK and implement the game rule in the package. Verify the mechanism independently of the requesting project.

## Current implementation and limits

The application chooses the stack at link time. [engine-game](../Jivat/application/main.cpp) uses the platform and Mod Kit runtime. [Gothic2Notr](../Jivat/common/gothic.cpp) creates RPG sessions for stock and standalone games, including playerless ones. `@none` removes the player, independently of this build choice. The [optional RPG audit](../reports/engine/2026-12-26-optional-rpg/README.md) traces the dependencies. [Reproduce the CI checks](../reports/engine/2026-12-26-optional-rpg/README.md#проверка-независимой-сборки) to inspect the build graph, extracted objects and two games separately.

These are responsibilities. The [C++ layer rules](../scripts/engine_layers.py) place [manifest parsing and ordering](../Jivat/common/modkit/manifest.h) in `modkit`. [PackageHost](../Jivat/common/modkit/packagehost.h) in `engine-modkit-runtime` accepts one script-only game with `@none`, without dependencies or RPG services. It supports hotkey events, scalar state, clock changes and one text HUD. [Beacon Relay](modding.md#beacon-relay) keeps its puzzle rules and feedback in Luau. Both hosts share script discovery, VM budgets, state storage and common commands. Inventory, actors and RPG events remain in `rpg`. The shared reader preserves the raw archetype. The RPG entry point applies its player default and stock package priority. They cannot detect a game-specific rule hidden inside a shared function. Review that boundary in the diff.

SDK v4 supports standalone RPG packages and a [playerless camera and clock scene](modding.md#a-standalone-scene-without-a-player) without Gothic II data. Try [Ashvale](../mods/examples/ashvale_demo/) with `--game` and an engine core. Other genres may require new capabilities. Check [current limits and validation steps](modding.md) when planning a port.

### Per-step player commands

**How it works now.** [PlayerCommand](../Jivat/common/playercommand.h) carries movement axes, run, jump and look deltas. The island consumes it directly. RPG device input and server input meet at [PlayerControl::implMove](../Jivat/common/game/playercontrol.cpp) with an explicit actor. The client keeps its camera, focus, combat controls and UI.

For a server session, the host assigns a body to a player slot, calls `bindInput` on that slot for a fresh nonzero session handle, then submits at most one complete command per `nextInputStep()`. The source comes from the host, never from the payload. On each admitted step the host callback runs first. The session consumes inputs in ascending source order before world simulation. It resolves the body again and checks its entity ID. A missing command supplies neutral input. Disconnect drops pending input and releases the matching body. Detaching or replacing the world invalidates all sources.

**Limits.** This is an in-process interface. The host owns authentication and source lifetime. The session never recycles a handle. Zero indicates binding failure. RPG axes accept −1, 0 or 1. Yaw and pitch deltas are limited to 180 and 90 degrees respectively. Late, future, duplicate or invalid input is rejected. Look follows the actor's existing movement restrictions. No remote combat, menu actions, prediction or transport is included.

**Plan and log.** M3 (#2793) starts with locomotion, turning and jump. Leave sources unbound to use local input alone. Run `check-standalone-game` for two sources and `scripts/island.sh` for the platform-only route.

### Participant events

**How it works now.** For server gameplay, bind each slot with
`bindInput(slot, participant, party)`. The host supplies stable nonzero participant
IDs and stable party IDs for the lifetime of the save. Zero party means solo.
A movement-only binding has no participant and cannot dispatch SDK events.
Use `dispatchModEvent(source, object, event, deliver)` after authorizing the
interaction. The host chooses the event and object. The session checks the
source, controlled body and object existence. Its delivery callback receives
the intended input source and event after commit. Route by that source and
discard replies if the connection has gone away.

**Limits.** The host owns authentication, party membership, reach and game-specific
permissions. The session supplies no transport or persistent account directory.
Use ordinary events to omit participant privileges. Scoped state lives in
the package save bucket. The [SDK reference](../sdk/v4/api.md#query) describes
access, migration limits and an example.

**Plan and log.** M9 (#2800) adds participant context, scoped state and
addressed events. `check-standalone-game` exercises two players in the external
meadow package and reconnects a participant in a different slot.

### NPC conversation turns

**How it works now.** For a server session, call `beginNpcTurn` with the
input source, a strictly increasing sequence, an active NPC and the sources
allowed to hear the speaker. Only forward accepted turns. Each source can have
one pending turn. Two participants can speak to the same NPC independently.
The returned speaker, addressee and witness IDs come from live server bindings.

Call `finishNpcTurn` once for the complete reply. Use the same resulting
routes for audio and subtitles. Private replies go only to the initiator.
The listener lists restrict witnesses only. Audible replies also reach original
witnesses still eligible at reply time. Cancel the turn if the initiator
loses permission. Bind callbacks to the originating session, since a new
session may reuse source and sequence numbers.
Disconnect drops pending speech. A new connection never inherits the old
route. Use `Cancel` on service failure or timeout to release the turn.

[SessionSpeech](../Jivat/ai_bridge/sessionspeech.h) connects a headless game
to the [cooperative AI endpoint](protocol.md#cooperative-speech-v70). Create
one instance per session with the AI base WebSocket URL. The bridge appends
`/coop` and identifies the active world pack at handshake. Call `pump` on
the game thread with monotonic milliseconds, a listener lookup per NPC and
a delivery callback. Once connected, `submit` accepts typed text or a complete
utterance from a client. The callback receives the input source, UTF-8 text
and WAV together. Only the client captures or plays sound.

**Limits.** The host selects the persona and hearing policy. Omit the
bridge to disable this path. Destroy it before its session and create a
fresh bridge after connection loss. It does not replay pending turns.
Replies are complete lines, independent of the single-player dialogue history.
The host API does not provide a multiplayer lobby, microphone UI or game
packet transport. The existing single-player speech path stays available.

**Plan and log.** #2802 adds simultaneous turns, duplicate suppression,
private replies and delayed completion to `check-standalone-game`. From
`server/`, run `uv run python -m tests.test_voice ../Jivat/build/jivat/gothic-standalone-game-contract`
after building the contract. Its loopback fixture runs the meadow and Python
server with deterministic ASR, reply and voice fixtures. Both participants
receive the public WAV and subtitle. Only participant 22 receives the private
pair. The server sends a delayed reply after participant 11 reconnects, then
disconnects during turn four. Neither reply reaches a player and simulation
ticks continue. No audio devices or external model services are required.

### What an NPC knows about a participant

**How it works now.** The package records an action in the same transaction
as the inventory change. Use a unique fact ID per event. Read the player
number from `query.participant()` on the host. A slot, body name or network
connection can change. Keep the action on the participant's NPC record and
name witnesses and reports explicitly. For example, inside a transaction:

```luau
local c = assert(query.participant())
local merchant = assert(c.object)
-- guard is the entity ID of the guard who saw the theft.
tx:emit_fact("market:cup_1", "took a cup", {
  scope = "npc", subject = "PARTICIPANT:" .. tostring(c.player),
  tags = {"actor:Jan", "target:" .. merchant, "attitude:negative",
          "witness:" .. guard .. ":Guard", "report:" .. guard .. ":" .. merchant}
})
```

The actor tag supplies a display name. The target does not automatically
witness the event. Omit the witness and report tags for a hidden action.
A report requires a named direct witness of that action. The package decides
when a report happens. Use the same ID to update a fact. Use `global` only
for public information.

[SessionSpeech](../Jivat/ai_bridge/sessionspeech.cpp) sends the saved facts
as a facts-only `mod_catalog` on first use and after changes. On load create
a fresh bridge for the restored game. Each turn captures its snapshot before
speech recognition. [PeopleKnowledge](../server/src/gothic_ai/people_knowledge.py)
selects observations and reports by participant number and NPC entity ID.
Two actors with the same persona do not share observations. The last known action in log order supplies the speaker's disposition
(`positive`, `negative` or `neutral`, default neutral). Dialogue includes up
to three recent personal and three public facts. The single-player memory
store stays separate. Omit participant facts to disable personal reactions.

**Limits.** The package log retains 256 facts. A snapshot over 1 MiB rejects
the turn. Reports are one hop. Packages own perception and attitude rules.
The host checks a region crossing within a world. Scene changes and live
model quality are outside this check.

**Plan and log.** #2803 extends `test_social_subject.py` and the standalone
contract. From `server/`, run
`uv run python -m tests.test_voice ../Jivat/build/jivat/gothic-standalone-game-contract --memory`.
A merchant remembers help, learns about one theft from a guard and never
hears about another. The fixture checks both speakers after swapping slots,
crossing a region boundary and loading the save made before either theft.

### Rejoining a server world

**How it works now.** The first successful server binding reserves an NPC's
entity ID for a nonzero participant. On disconnect the host calls
`disconnectInput(source)`. The slot and queued commands expire. A conscious
NPC resumes its routine. After authenticating a returning participant, call
`reconnectInput(freeSlot, participant)` to use the saved party or pass the
current party explicitly. The server returns a new input source, or zero for
unknown participants, unavailable bodies, occupied slots and duplicate joins.

`GameSession::HeroStorage` writes the roster version and count in `game/session`
only when participants exist. The loader cross-checks both against the separate
`game/participants` entry. Each record holds the participant, party, NPC entity
ID and whether the NPC was controlled. The world serializes each body and its
inventory once. The package owns scoped state, quests and facts. AI Bridge
records the memory branch and sequence when installed. Loading forks the
branch at that sequence. Package compatibility is checked before restoring the
world. The server resolves the roster against active NPCs and treats saved
connections as disconnected. No slot, input source or pending command persists.

**Limits.** Use server mode for a co-op save. An anonymous extra controller
must disconnect before saving. Keep participant IDs stable across restarts.
The host owns authentication and connection lifetimes. Detaching a world
clears its bindings. Transferring a party between worlds is outside this flow.
Single-player saves retain the existing session layout.

**Plan and log.** M12 (#2801) extends `check-standalone-game`. To exercise a
process restart, run `gothic-standalone-game-contract --save-coop FILE` with
a fresh path, then `gothic-standalone-game-contract --load-coop FILE`. Compare
the two M12 lines. Participants 22 and 11 return in reverse order to the same
two NPCs with 7 and 3 herbs respectively. Their personal flags differ. Both
see party 7, one quest and one fact. The new AI branch names the saved branch
as its parent at sequence 17. The contract uses the headless meadow package,
the host API and the bridge's session message without a live AI service.

### Fixed-step RPG server sessions

**How it works now.** Create a [GameSession](../Jivat/common/game/gamesession.h) with headless resources and `Mode::Server`. The host calls `advanceServer` with elapsed milliseconds from its own clock. Each 16 ms step waits for the physics readiness check, invokes the host's ordered command batch once, then advances the clock, rules, world, mods and animation. A missed terrain deadline consumes no commands. At most four steps run per call. Longer stalls drop excess whole steps and retain the fraction below 16 ms.

[Player activity areas](world-streaming-npc.md#player-activity-areas) determine AI and collision work independently of the local camera. Server sessions have no camera, local player or audio device. NPCs can assess a nearby participant, enemies, bodies and passive events.

**Limits.** The default client still uses `tick`, including headless clients with a free camera. Save v65 keeps a neutral camera record. Server loads reject a local hero and start with no pending host time. Additional controllers need a [saved participant](#rejoining-a-server-world) to remain connected during a save. Client scene transitions, a network listener and command transport are outside this loop.

**Plan and log.** M2 (#2792) adds a host clock to the RPG session. The `check-standalone-game` contract compares two seconds on the meadow at simulated 30, 60 and 120 FPS, then checks NPC persistence and recovery from a stall.

### Controller ownership in RPG sessions

**How it works now.** [World](../Jivat/common/world/world.cpp) binds a nonzero session-local `PlayerId` to one active NPC at a time. The caller supplies the slot independently of the connection and the NPC's entity ID. `assignPlayer` validates the target before releasing the old body. A living, conscious NPC resumes its AI routine on release. Death retains ownership until release or removal. [GameSession::controlledNpc](../Jivat/common/game/gamesession.cpp) returns no input target while the actor is down or in transit. Resolve it again for each action. Never retain the pointer across world changes.

**Compatibility and limits.** The local slot backs `player()` and the existing camera. Additional slots do not rebind the story symbol `HERO`. The SDK's `query.is_player(entity)` sees controlled bodies. Only the local slot receives device input today. The session provides no network transport or second view. Leave additional slots unassigned for single-player behavior. Scene changes and standalone world snapshots require all additional slots to be released.

**Plan and log.** M1 (#2791) adds world-local ownership and invalidation. Check `check-world-npcid` for two controllers, `check-standalone-game` for single-player and playerless packages, and `teleport-streaming` for local transfers. The [M0 audit](../reports/engine/2026-12-27-multiplayer/README.md) tracks the later input, interest, SDK and persistence work.
