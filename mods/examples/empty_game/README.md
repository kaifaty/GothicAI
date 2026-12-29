# Empty RPG Template (`empty_game`)

Minimal standalone Action-RPG package (`kind = "game"`) built for **Phase R1** of the standalone RPG engine roadmap. Runs directly on `engine-platform` + `engine-rpg` + `assets/engine-core/` with **zero** Gothic II files or `GOTHIC_DIR`.

## Running

1. Generate the open meadow terrain chunks (not committed to git because `.glb` files are excluded from git):
   ```bash
   ./Jivat/build/jivat/gothic-standalone-game-contract --write-world /tmp/empty_game_run
   ```
2. Launch without `GOTHIC_DIR` or `JIVAT_BASE`:
   ```bash
   ./Jivat/build/jivat/Gothic2Notr -window --game /tmp/empty_game_run
   ```
   - Opens the standalone Main Menu (`New Game`, `Load Quick Save`, `Quit`).
   - In-game: move with `WASD`, open Pause Menu with `Esc` (`Quick Save`, `Load Quick Save`, `Mod Hub (F11)`), or press `F11` directly to open Mod Hub.

## Party travel vote

**How it works now.** The server host calls `GameSession::dispatchModEvent`
with the bound input source. The [party script](scripts/party.luau) uses only
`query.participant()` for identity, party and the host-selected destination.
Omit these events for single-player play.

1. Dispatch `empty_game:party_join` after each bind or reconnect and
   `empty_game:party_leave` before an orderly exit. A group can have up to
   four members. A roster change invalidates pending consent.
2. With at least two members, send `empty_game:propose_travel` with a
   destination object. The proposer agrees immediately. Each member receives
   `empty_game:travel_vote` with a numeric vote ID in `value`.
3. Dispatch `empty_game:answer_travel` with the same object and payload
   `{id = voteId, accept = true}` or `accept = false`. Any member can cancel.
   Unanimous consent sends `empty_game:travel_ready` once per member.
   A refusal sends `empty_game:travel_cancelled`. Both carry the vote ID.
   Stale replies and replies for a different object have no effect.

**Limits.** Votes live in the package VM for the session. The next party
action checks for disconnected actors. Re-register returning players even
if no tick elapsed. The host must authorize the target and keep the group
within capacity. Readiness does not move the party between scenes.

**Plan and log.** #2804 starts with membership and consent. The
`check-standalone-game` server input scenario checks refusal, disconnect,
rejoin, stale and duplicate replies, unanimous consent and explicit exit.
