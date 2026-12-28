# Achievement toast in play, 2026-10-28

Check the type of toast `feat_toast` (Protocol v53, [achievements.md](../../../docs/achievements.md#as-you-can-see-the-player)) on Mac, frames of the engine itself.

How to remove: [`toast_probe.py`](toast_probe.py) - a fake AI server. After downloading the world, it waits for 12 c and toasts every 9 with category icons from the style set.  [`toast.bench`](toast.bench) test bench with `ui on` captures frames with interface. Window - 1280×800, new game.

```
uv run --with websockets python toast_probe.py 47899 server/src/gothic_ai/assets/feats/categories
JIVAT_BENCH=toast.bench JIVAT_BENCH_OUT=out JIVAT_BENCH_REALTIME=1 GOTHIC_AI_URL=ws://127.0.0.1:47899 \
  Gothic2Notr -g <Gothic II> -window -devmode -nomenu -nointro
```

 `out` folder must be created in advance: if it is not, the game falls on the save frame.

- [`toast-full.jpg`](toast-full.jpg) — frame. The toast is in the upper left corner and does not touch the enemy's health strip, subtitles and the deal window on the right.
- [`toasts.jpg`](toasts.jpg) — three-toast.

In the first run, the long name ("Wolves Who Were Not") was carried over and hit the line. Now the height of the name is considered by transfer, and the toast has become wider - the name of four words fits in one line.
