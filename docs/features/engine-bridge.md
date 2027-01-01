## Engine bridge

Part of the [feature registry](../features.md). See the [column guide](../features.md#reading-the-columns).

| Feature | How to disable | Module | Verification | Document |
|---|---|---|---|---|
| [Island client capture](../network-session.md#visual-demonstration) | Unset `ISLAND_SHOTS_DIR` (default) | `tests/island_network_view.h` | `check-island-network` on Unix | [Private sessions](../network-session.md) |
| Movement histories | `JIVAT_ENABLE_NETWORK=OFF` (default) | `network/prediction.h`, `network/interpolation.h` | `check-replication`, `check-island-network` | [Movement histories](../network-session.md#movement-histories) |
| Public entity snapshots | `JIVAT_ENABLE_NETWORK=OFF` (default) | `network/replication.*` | `check-replication`, `check-island-network` | [Private sessions](../network-session.md) |
| Dedicated server | Omit `jivat-server` | `network/servermain.cpp`, `network/coopruntime.*` | Two guests, empty world, rejoin, restart | [Server](../network-session.md#dedicated-server) |
| Co-op menu | Omit `jivat-coop` | `Coop.svelte`, `coop.py`, `network/coopmain.cpp`, `network/coopworld.*` | Two launchers, `check-network` | [Launcher menu](../network-session.md#launcher-menu) |
| Private game session admission | `JIVAT_ENABLE_NETWORK=OFF` (default) | `network/session.*` | `check-network` | [Private sessions](../network-session.md) |
| Bridge to the AI server | `GOTHIC_AI=0` | `ai_bridge/aibridge.cpp`, `ai_bridge/bridge_host.cpp` | `gothic-ai-bridge-contract` and e2e | [protocol.md](../protocol.md) |
| Change the `body_watch` list under lease or with a capture application (v45) | no; without owners, there is a complete reset | `ai_bridge/aibridge.cpp`, `common/game/bodyobservations.*`, `common/game/bodycontroller.*` | `gothic-body-watch-test`; e2e `neural` | [npc-body-api.md](../npc-body-api.md), [npc-body-observations.md](../npc-body-observations.md) |
| Staffing conditions, responses and dialogue options are executed as prepared programs StoryGraph | In the regular game is included constantly | `ai_bridge/dialoggraph.cpp` | e2e `graph`, `programs` | [story-graph.md](../story-graph.md) |
