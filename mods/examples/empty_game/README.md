# Empty RPG Template (`empty_game`)

Minimal standalone Action-RPG package (`kind = "game"`) built for **Phase R1** of the standalone RPG engine roadmap. Runs directly on `engine-platform` + `engine-rpg` + `assets/engine-core/` with **zero** Gothic II files or `GOTHIC_DIR`.

## Running

1. Generate the open meadow terrain chunks (not committed to git because `.glb` files are excluded from git):
   ```bash
   ./OpenGothic/build/opengothic/gothic-standalone-game-contract --write-world /tmp/empty_game_run
   ```
2. Launch without `GOTHIC_DIR` or `OPENGOTHIC_BASE`:
   ```bash
   ./OpenGothic/build/opengothic/Gothic2Notr -window --game /tmp/empty_game_run
   ```
   - Opens the standalone Main Menu (`New Game`, `Load Quick Save`, `Quit`).
   - In-game: move with `WASD`, open Pause Menu with `Esc` (`Quick Save`, `Load Quick Save`, `Mod Hub (F11)`), or press `F11` directly to open Mod Hub.
