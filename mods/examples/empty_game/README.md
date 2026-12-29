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

## Co-op party rules

**How it works now.** The server calls `GameSession::dispatchModEvent`
with the bound input source. The [party script](scripts/party.luau) uses
`query.participant()` for identity. One party of 2–4 shares the world clock.
Omit party events for single-player play.

- Send `empty_game:party_join` after binding or reconnecting each player and
  `empty_game:party_leave` before an orderly exit. Movement, crossing cells
  and returning are independent. Menus stop local input only. The server
  continues advancing the world. The package offers no group fast travel.
- Friendly hits deal zero damage. The killer keeps normal RPG victory XP. A member killing a non-player splits
  120 bonus XP equally between standing members within 30 m of the attacker.
  An isolated attacker keeps the full bonus. Leaving ends protection.
- With a standing ally, a critical wound leaves the victim at 2 HP.
  This is a package wound, not engine death. Wounded players can still move
  but cannot help, receive the party bonus or sleep. Another hit can kill them. For
  `empty_game:assist`, supply the wounded ally as the host-selected object.
  Within 2.5 m, assistance restores half maximum HP. If a hit leaves nobody
  standing, the wounded die and the package emits `empty_game:party_defeated`.
  The encounter ends without automatic resurrection.
- `empty_game:propose_sleep` starts a unanimous vote including distant members.
  The proposer consents immediately. Each member receives `empty_game:sleep_vote`
  with a numeric ID in `value`. Send `empty_game:answer_sleep` with
  `{id = voteId, accept = true}` or `accept = false`. Agreement advances
  the clock eight hours once, including across midnight, and sends
  `empty_game:slept` to each member. A refusal sends `empty_game:sleep_cancelled`.
  Roster changes invalidate consent. Stale and duplicate answers do nothing.
- Combat means positive damage dealt or taken by a member in the last five
  simulation seconds. A hit invalidates consent immediately and blocks sleep
  until that interval expires. Combat callbacks lack a participant route,
  so this invalidation does not broadcast a cancellation.

**Limitations.** The host enforces the single party and capacity. The VM
keeps votes and membership only for this session. A disconnect is detected
at the next roster check. Re-register participants even on immediate rebind.
Real inter-region streaming belongs to #3221.

**Plan and log.** #2804 replaced travel consent with sleep consent. Run
`check-standalone-game`. Its server scenario drives two actors across the
meadow cell boundary and back, tests the local pause flag, inventory and
progress, uses native ranged and melee hits, and checks consent with two
and four participants. The `[party]` rows report stage, both X/Z pairs
in centimetres, XP, HP, absolute world minutes and both HP limits.
Version 0.1.1 preserves schema 1 saves through an identity migration.
