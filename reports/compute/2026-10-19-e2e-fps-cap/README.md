#  FPS Limitation in e2e: Acceptance of 19 in October 2026

**12/12  Ryzen, 153, 0 Error.** Each scenario was played with the first game attempt `E2E_MAX_FPS=30`. No exceptions were needed;  `e2e.sh` list is empty.  30 repeats and 0 test runs are not required. `fight_reactions_bandits` he didn't come in.

 Mac `stages` has been twice over 7/7; in the replay, three windows of the log showed 28,75–28,79 FPS. Engine code, scripts, `gq.py`, `e2e_display_exclusive` list, and general INI didn’t change.

## Settings

- `scripts/e2e.sh` combines `[ENGINE] zMaxFps=30` with `[GAME]`, `[INTERNAL]`, `[SOUND]` settings in a `Gothic.ini` separate run. `E2E_MAX_FPS=60` target 60, `0` removes the restriction of an explicit record `zMaxFps=0`Deleting the key would inherit the baseline limit `Gothic.ini`.
- The only assignment of `Gothic::options().fpsLimit` is to read `system/SystemPack.ini [PARAMETERS] FPS_Limit` in [gothic.cpp](../../../Jivat/common/gothic.cpp#L41); starting-point — 0. [MainWindow::onSettings](../../../Jivat/common/mainwindow.cpp#L409) first, they use it, then `zMaxFps`. The reading of the latter comes from the INI run, then the basic run INI ([settingsGetI](../../../Jivat/common/gothic.cpp#L820)). There are no other `fpsLimit` assignments in the source codes.
- Both shared files were checked: Mac `/Volumes/DevSSD/Dev/games/Gothic II/system/SystemPack.ini` and Ryzen `~/gothic-ai/game/system/SystemPack.ini`: **`FPS_Limit=0`**, the second test after taking gave 0 on both. Positive value exceeds local limit; e2e prints a warning and leaves the file unchanged.
- `JIVAT_FPS_LOG=1` included in e2e by default. For these runs, both assemblies had `JIVAT_ENABLE_APP_CADENCE=ON`; Linux-binary taken from `b0e875916938…`, Mac assembled in this worktree. Bench and the live game keeps its settings.

## Ryzen

`LLM=fake`, `TIMEOUT=600`, one game launch per script through `scripts/ryzen.sh e2e`. `stages`, `crimes`, `crime_talk`, `trace_crime`, `noise` used a common source `save_slot_1.sav`; the rest of us are a new game. `neural-companion` connected to the current P30  Ryzen: **20 decisions fallback=0, service p95=6,49 ms**.

The first two launches are `BENCH_CLASS=quiet`, the rest are full-time `quick` next to batch applications allowed in the queue. Everyone's been through `gq`; waiting for the queue is not included during the table. Cancelled applications were not game attempts.

**Time and time CPU** — line `Consumed … CPU time over … wall clock time`  `journalctl --user -u gq-<id>.service`.  = CPU-seconds/ wall-seconds. This is the whole game application: the game, the server, the support processes; external P30 on live cores is not included in it. **FPS** = frame amount/time sum of full 10-second windows of `game.log`, including download. Target ceiling of the engine near 30,3 FPS (`1000/30 = 33` ms).

CPU unlimitedly taken from the journals of previous successful ordinary 18–19 runs in October. This is a historical comparison: versions and adjacent loads may have been different. Previous known experiments with limit are excluded. For two `fight_reactions_*` no previous applications for this scenario have been found.

| Scenario | Result | Application, with | Medium FPS | CPU, nucleus | CPU limitless | gq 30 FPS | gq limitless |
|---|---:|---:|---:|---:|---:|---|---|
| `stages` | 7/7 | 20,732 | 26,80 | 1,21 | 1,91 | `9a19e1239776` | `b706436173f1` |
| `crimes` | 28/28 | 53,874 | 26,87 | 1,20 | 1,74 | `aea279af24cf` | `3c573d56a8bd` |
| `crime_talk` | 30/30 | 60,682 | 29,04 | 1,08 | 2,36 | `57064b40e7f3` | `f9a547907e72` |
| `trace_crime` | 19/19 | 44,012 | 29,24 | 1,13 | 1,45 | `707b245ea359` | `a4b6e3588781` |
| `programs` | 17/17 | 47,295 | 29,34 | 1,04 | 2,23 | `fa5357fbac39` | `8ac392242ed7` |
| `noise` | 9/9 | 24,747 | 28,70 | 1,05 | 4,51 | `c513a4a1796f` | `fd0f47ea738f` |
| `m5b` | 14/14 | 37,126 | 29,16 | 1,75 | 2,14 | `058bde7f33ef` | `e39a04b759f0` |
| `orders` | 13/13 | 44,469 | 29,61 | 1,52 | 2,92 | `9cff09d9bdee` | `b843491c4b4e` |
| `calm` | 5/5 | 27,779 | 29,10 | 1,10 | 2,44 | `9ae15906b0ac` | `0b3bfbb74e44` |
| `fight_reactions_wolf` | 1/1 | 25,671 | 28,86 | 1,41 | — | `cbbc344467f5` | — |
| `fight_reactions_sight` | 1/1 | 20,510 | 26,32 | 1,50 | — | `283570c63caf` | — |
| `neural-companion` | 9/9 | 40,372 | 28,49 | 1,57 | 2,78 | `5faf1463e3de` | `79e3b7a83dfe` |

Total 12 time of game applications — **447,269 with**, CPU — **573,240 CPU-with**.

## Mac

Before both game launches checked `pgrep`; when the game is busy, an additional launch waited for another session. Local pytest didn’t launch at the same time as our games. `E2E_MAX_FPS` left unasked: the default is verified 30.

| Running `SCENARIO=stages LLM=fake scripts/e2e.sh` | Result | Full windows | Medium FPS |
|---|---:|---:|---:|
| Normal window size | 7/7, code 0 | 1 | 24,46 |
| Repeat, `TEMPEST_WINDOW_SIZE=640x360 TEMPEST_BACKGROUND=1` | 7/7, code 0 | 6 | 24,63 |

In the second run, three windows gave 28,79, 28,75 and a new window 28,77 FPS; others: 19,28, 25,57 and 16,68. The full average contains all windows, including downloads and short-script pauses. The same initial save was used for both.

## Code checks

`uv run --no-project --with pytest python -m pytest -q scripts/tests/test_e2e.py` — **11 passed, 24 subtests passed**, 1,65 s  30/0/60, CharacterVirtual and TTS co-save with ENGINE, existing INI records, 0/60 test exclusion and explicit value priority  SystemPack warning, 0 forwarding to Ryzen and previous 2 error code when incorrect CharacterVirtual.

Initial checks revealed two preparation errors, both corrected the empty array under `set -u` in Mac Bash 3 and  CP1251 Commentary on `SystemPack.ini` BSD awk  UTF-8 locale. For the latter, a byte is added fixture; reading `LC_ALL=C`. After the corrections, there were no game breakdowns.

`bash -n scripts/e2e.sh scripts/ryzen.sh` and `git diff --check` passed. Complete pytest and complete e2e regression were not triggered by the problem conditions. Local raw logs – `.ryzen/e2e-fps-cap/` (outside git).
