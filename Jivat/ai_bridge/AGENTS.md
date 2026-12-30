# Jivat/ai_bridge/ — game bridge to the AI server

See the [project map](../../docs/map/engine.md#engine-subsystems) for bridge components, [the protocol](../../docs/protocol.md) for messages, [the story graph](../../docs/story-graph.md) for story data and the root [AGENTS.md](../../AGENTS.md) for shared rules.

- **After editing**, build with `scripts/build-engine.sh` and run one relevant e2e scenario with `SCENARIO=<name> scripts/ryzen.sh e2e`. Ryzen builds the same game code for Linux. Build the `storygraph/` converter separately. See `docs/story-graph.md` for commands and `--check` modes.
- **Warnings are errors.** The `AiBridge` build uses `-Wall -Wconversion -Werror`. Apple clang on Mac and gcc on Ryzen catch different things. A successful build on one machine can fail on the other.
- **Threads.** The WebSocket thread only queues messages. Parse them and interact with the world on the main thread in `Impl::onTick`. The incoming message handler is `Impl::handle`. Never access the world from the WebSocket thread.
- **The bridge replies only during a world tick.** During videos and pauses the server receives no reply until the game returns to the world.
- **Game and protocol text use UTF-8.** Preserve the original characters when exchanging dialogue, names and journal messages.
- **Protocol changes require three version updates.** [Reserve a number](../../docs/protocol.md#reserving-a-number) first. Update `ProtocolVersion` in `aibridge.cpp`, `PROTOCOL_VERSION` in `server/src/gothic_ai/protocol/core.py` and the heading in `docs/protocol.md`. Edit the message schema in `server/src/gothic_ai/protocol/` as well.
- **In-game debugging** uses the console command `ai status | attach <npc> | detach | follow <npc> | stop <npc> | dialogs <npc> | skip <npc> | ptt start|stop|cancel | cue <npc> <gesture> [L|R] | leak <npc> <emotion> <upper|lower>`.
