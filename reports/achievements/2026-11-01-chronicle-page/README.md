# The "Chronicle" tab in the diary, 2026-11-01

Check tab type ([achievements.md](../../../docs/achievements.md#how-it-works-now), v55 protocol) on Mac, game window frames.

 [`chronicle_probe.py`](chronicle_probe.py) – a front AI server, responds to `chronicle_get` with a sample: three achievements of fate (one with the epilogue shown) and two forks of other destinies. The images are two real `~/.local/share/gothic-ai/feats/` prints, the rest are category emblems. [`shot.sh`](shot.sh) launches a game with a test bench, which the `diary chronicle <N> [open]` team opens the diary on the tab. Playing in the diary on pause with the test bench, so the window frame is taken from the outside (`screencapture -l`, window number — [`winid.swift`](winid.swift)).  1600×1200 window, new game.

```
uv run --with websockets python chronicle_probe.py 47899 server/src/gothic_ai/assets/feats/categories ~/.local/share/gothic-ai/feats
swiftc winid.swift -o winid
GOTHIC_DIR=<Gothic II> ./shot.sh list "chronicle 4"
GOTHIC_DIR=<Gothic II> ./shot.sh open0 "chronicle 0 open"
```

- [`list.jpg`](list.jpg) — list: Fate, "Other Destinies,"Forks, "Chapter 2, Day 5"and "Chapter 1, Day 1"; selected "Spared the Thief" (brightest of the others). The tab "Chronicle" - the fifth under the "General information", with a frame; date and time below.
- [`open0.jpg`](open0.jpg) — record of his fate: engraving, title in two lines, line and shown epilogue ("Later Lothar saw live wolves himself…").
- [`open3.jpg`](open3.jpg) — recording of another fate with real engraving: "Another fate: chapter 2, day 5".

What was corrected for the first frames: the tab ran over the date and time (they are now shifted by a step down); the tab had no frame frame is (part of the background of the diary, the strip with the line is copied a step lower, only in the left column); the long title and the line "Another Fate..." were cut to one line.

The name NPC in focus ("Xardas") shines through the diary - so in the original Jivat diary, the tab here has nothing to do with it.
