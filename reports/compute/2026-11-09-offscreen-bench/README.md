# Bench has no window on Ryzen (2026-11-09)

## Goal

Bench on Ryzen draws images inside the engine, with no screen window and no X server. Then the benches go parallel as much as the processor, memory and video memory allow, rather than two columns of the screen. They stop depending on who is doing what on the Ryzen desktop: Windows do not pop up when the user plays or writes video, and a closed window no longer slows down the bench to the end of the game 1 FPS. Photos, videos and reports remain the same as the window bench.

## How now and why

- Playing Ryzen — X11 client Xwayland 24.1 in GNOME 50 session Wayland. The Mutter window is closed or folded without frame signals, and Xwayland moves it only on the spare timer once per second (`TIMER_LEN_FLIP` = 1000 ms in a single second `hw/xwayland/xwayland-present.c`; [MR 884](https://gitlab.freedesktop.org/xorg/xserver/-/merge_requests/884), [issue 1664](https://gitlab.freedesktop.org/xorg/xserver/-/issues/1664), [mutter#1636](https://gitlab.gnome.org/GNOME/mutter/-/issues/1636)). A fixed-step bench then goes ten times longer and is killed by a watchman.
- `Minimized`  X11 – stub (`x11api.cpp:399-403`): the 800×600 window is visible. Therefore PR #1067 the bench occupies the column of the screen, and at the same time no more than two.
-  Ryzen — 1920×1080 screen at 199,92 Hz. The swap chain selects FIFO (`vswapchain.cpp:436-450`), so the window limits the 5 ms. The `dt<5` (`mainwindow.cpp:1101`) logic limitation doesn’t work: each frame is one step.
- Resources of the game bench on `gq` (1415 benches)  RAM `memory.peak` peak is the median of 0,95, p95 1,95, p99 2,91 GiB; some of them are in the 5 GB. Video Memory – about 1,4 GB per game. Announced 4 stream, 5 GB RAM, 3 GB VRAM.

## How other projects solve this

- **Unreal `-RenderOffscreen`**: the engine draws in its rear buffer without a window; it also runs a screenless mode in the simulator CARLA ([documentation CARLA](https://carla.readthedocs.io/en/0.9.9/adv_rendering_options/)). Traps on Linux/Vulkan: Falling when an empty window goes into the creation of a surface ([forum](https://forums.unrealengine.com/t/bug-sdl_window-parameter-being-null-when-calling-sdl_vulkan_createsurface-with-renderoffscreen/136958)); memory-building; all-process GPU 0.
- **Windowless Vulkan** ([examples Sascha Willems](https://saschawillems.de/blog/2017/09/16/headless-vulkan-examples/)): copy and device without surface extensions, drawing in your picture, reading through an intermediate buffer, obvious barriers.
- **`VK_EXT_headless_surface`** not suitable: in the NVIDIA 615.71 driver on Ryzen it's not ( `libnvidia-glcore` only xlib, xcb, wayland and display).
- **A X server or composer** (Xvfb, weston, gamescope without screen) is not suitable: on Ryzen they are not, and you can not put packages to agents.
- Common trap: without the display of frames, no one keeps pace. It must be set yourself, otherwise the number of drawings changes by step and everything that depends on the wall clock.

## Our engine's capabilities

By code (research 2026-11-09):

- There's no windowless way. The window is `XCreateWindow` in `x11api.cpp:290-349`, the surface is only `vkCreateXlibSurfaceKHR` (`vswapchain.cpp:269-274`). The instance requires `VK_KHR_xlib_surface` (`vulkanapi.cpp:122-126`), the device asks for display support from the X display (`vdevice.cpp:827-863`). When the display is empty, `X11Api` drops into `XOpenIM` and `XPending` (`x11api.cpp:256, 595`).
- But drawing is no longer tied to the swap chain. `Renderer::draw(result, …)` draws in any `Attachment` and takes the size of the targets from it (`renderer.cpp:819`). Images (`shot`), video (`rec`) and interface shots are separate renderings in RGBA8 with reading through `readPixels` (`renderer.cpp:2747-2775`, `mainwindow.cpp:1305-1319, 1533-1549`). The swap chain does not read any capture; the swap chain format does not affect the values (`tonemapping.frag:131-133`).
- The device and pictures without a window already work in the tests of the engine (`tests/asset_digest.cpp:289-292`, `tests/material_texture_test.cpp:1071-1072`).
- Window sizes: the interface is drawn by the `w()/h()` widget (`window.cpp:41-49`), the camera takes the size of the swap chain when changing the size and the size of the window when loading the world (`mainwindow.cpp:454, 1411-1412`).
- Tempo: The frame is waiting for the fence of its slot (2 frame in flight, `resources.h:72`), showing FIFO and purchasing the picture (`vswapchain.cpp:529-561, 606, 620`), then the limiter `maxFpsInv` (`mainwindow.cpp:1597-1605`).
- Without display loses meaning: the `Present` zone of the profiler, `LoadProbe::presented`, `[app-cadence]` by `JIVAT_FPS_LOG=1`, the FPS counter and low-1 %. Therefore, the frame measurements remain benches with a window.
- Screenless runner (`gothic-body-runner`, `BENCH_HEADLESS=1`) does not draw at all (`Resources` without a device, `bodyrunner.cpp:1495`), it is not suitable for drawing.

## Approach

1. Tempest  Linux gets a windowless mode (`TEMPEST_OFFSCREEN=1`): a window without a X window size `TEMPEST_WINDOW_SIZE`. Without `DISPLAY` X does not open at all, and Vulkan is created without surface extensions and without a queue of display.
2. `MainWindow` in this mode, draws a frame not in the swap chain, but in his picture of the size of the window and does not show it. Captures don't change.
3. Tempo holds the limiter: by default, the frame is no shorter than 5 ms (200 frames per second, like the window on the Ryzen screen), so that each frame is one step, as it is now. The frequency is given to the environment variable, 0 without limitation.
4. `ryzen.sh` the default bench is `gq` without `--display`, without `desktop()` and window position. The window stays where it is needed: `RYZEN_BENCH_WINDOW=1`, `KEEP=1`, `JIVAT_BENCH_VISIBLE=1`, `quiet` (class measurement), `JIVAT_FPS_LOG=1`, `streaming-flythrough`. Mac change.

## Acceptance

- Same scenario with images and `rec` on Ryzen: no window and with a window. The images match within the scatter of the two runs with the window (2026-11-09: max 1 level, average 0,0), `events.jsonl` are the same, video of the same length and size.
- Without a window, the bench is taken with `DISPLAY` and `WAYLAND_DISPLAY`.
- Four benches without window at the same time: not a single window of the game appears on the Ryzen screen, not one more than one on the screen 25 %, `oom_kill` 0. Peak video memory for the game - by `nvidia-smi`; we will decide how much VRAM to declare.
- Bench with a window (`RYZEN_BENCH_WINDOW=1`) works as after PR #1067.

## Outcome

Live 2026-11-09 check on Ryzen (PR #1078). Screenplay: snapshot, 4 with `rec`, 12 with the world, second shot, frame 800×600.  17 runs without window and 2 runs with window in four folders, including four benches served simultaneously.

- **Pictures.** No window vs window – no more 2 levels per channel and no more 25 pixels per channel 480 000. Without a window between each other – the same number (2 level, up to 23 pixels). Scatter gives you a run, not a regime. `events.jsonl` the same is true in line, except `speed` in `rec_stop`: this is the share of real time by clock. Video everywhere 800×600, 120 frames, 4,0 s
- **Windows.** The observer interviewed Ryzen once in 2–8 s Games without a window do not have `DISPLAY`, `WAYLAND_DISPLAY` and `XAUTHORITY`, there are `TEMPEST_OFFSCREEN=1`; there were no windows of these games on the screen. The observer himself is checked on the window bench and on someone else's e2e: their windows and `DISPLAY` he sees.
- **Parallelity.** Four of my benches did not match at once in any of the three runs: nearby were someone else’s assembly (12 GB), a bench with a window and a window e2e. At the same time, they went up to four games - three without a window and another with a window. They are limited by memory: 4 × 5 GB – the entire budget in 20 GB. Bench without a window does not wait for a window slot: an exclusive bench with a window of another session went next to him.
- **Speed.**  `rec` is recorded in parallel sets at 104–132 % real time, alone - 123 %, that is, no more than 15 % slower. The game takes 14–19 with 15–18 alone; almost all this time, the world is loading.
- **Memory.** `oom_kill` 0 all-in. Peak RAM game without window on `memory.peak` — 1,03–1,30 GB. Peak video memory for the game on `nvidia-smi` — 0,70 GB (games with a window next to it - 0,57 GB). In the previous "about 1,4 GB", apparently, entered and 0,6 GB, which the card holds without games. Therefore, the benchmark without a window declares `--gpu-mem 2G` as e2e: at 3 GB only three benches were going at a time, now they are held by memory.
- **Memory of the bench - 4 GB** ( `gq` magazine on the same day). Number of benches near limited 5 GB RAM per game. Magazine – 1560 Benches with 19 October:
  -  `memory.peak` peak - median 0,94 GiB, p95 1,95, p99 2,91;
  - the most severe scenario, `gi-clips`, — p90 3,12 and maximum 3,58 GiB;
  -  4 GB - 8 runs, 7 of them ran exactly to the declared limit.

  These seven are single emissions (the eighth, `hero-2h` with a 4,64 GB, was only run once). In the same scenarios, the rest of the runs give 1–2 GB, and the ejection goes to 2–9 times longer; most of them are from bisect sessions. `water-bisect` with the declared 8 GB rested on 8,00, that is, such a run fills any limit. `oom_kill` 0 all: Ryzen 36 GB swap, and `gq` limits only `MemoryMax`. Therefore, a windowless bench declares 4 GB and five benches are placed in 20 GB. Bench with the window remained on 5 GB: it is already holding the screen.
