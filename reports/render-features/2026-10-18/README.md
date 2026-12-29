# Modern Jivat rendering functions on Mac and Ryzen — 2026-10-18

Checked out what modern Tempest/Jivat render functions work on our machines today, without editing the engine code. One `main` (`f3751c1f`), two booth points, 1920×1080, for each setting - a separate game.

- ** Ryzen (RTX 3080, Vulkan) is used to draw everything.** The test bench rests on the processor: **136–146 FPS** at any setting. The video card frame is **≈1,4 ms** by default and **≈2,6 ms** with the heaviest set of `-vsm 1 -gi 2` (in terms of 2100 MHz).
- ** Mac (M1 Pro, Metal) runs everything except the trace path.** It's a narrow machine: by default **62 FPS**, GPU is occupied by **≈69 %**. GI-samples load it up to **99 %**, FPS fall **41–45**.
- **`-rt 1`  M1 works without hardware tracing** and it makes the most noticeable difference: at night, the lights and torches appear shadows, the light stops passing through the walls. Price: **−4…5 FPS** and **+0,9 GB** memory GPU. On Ryzen, it's already on by default.
- **`-rtsm 1`  `-vsm 1` gives M1 the same shadows without loss FPS:** **67–68 FPS** vs. 62 by default. They replace two passes of cascading shadow maps.
- **`-vsm 1` and `-gi 2` draws debugging meters on the screen**, both-machine.
- **Traceability path** (`toggle pathtrace`)  Ryzen only draws a static world, without a hero and NPC, and does not respond to the change of time of day. On Mac, he gives out garbage when **1,4 FPS**.
- **`-aa 2` no different than `-aa 1`** — it's a flag-breaking error. The remaining finds are in the section ["Errors found"](#errors-found-not-corrected).

## Bottom line: function x machine

"Works –" the game starts, the script runs to the end, the picture is correct, there are no errors in the log. FPS — the average of two points of the (test bench city / farm). GPU — counter-estimation, see. ["Measurement method"](#measurement-method).

| Function | Flag | Ryzen, RTX 3080, Vulkan | Mac, M1 Pro, Metal | Visible benefits |
|---|---|---|---|---|
| Smash shaders, smacklets | `-ms` | **defaulted**, work. With `-ms 0` the same picture, the same 138–144 FPS and ≈1,4 ms GPU | defaulted. **`-ms 1` work**, the picture is the same, but slower: **55 FPS** vs 62, +1 ms GPU, +0,4 GB | no: same picture (PSNR ∞ Ryzen;  Mac ∞ in the city, 73 dB on the farm) |
| Ray query: shadows of spot lamps, shadows of the sun beyond the cascades | `-rt` | **defaulted**, work. `-rt 0` saves ≈0,2 ms and ≈280 MB, but loses shadows from fixtures | defaulted. **`-rt 1` work**: **57–58 FPS**, +0,5 ms GPU, +0,9 GB | **night-time**: shadows of lanterns and torches, light does not pass through walls. In the daytime, only distant shadows |
| GI: sample | `-gi 1` (need `-rt`) | **work**: 138 / 143 FPS, ≈2,1  GPU (+0,7), power 80 → 131 W | **it works but it's hard**: GPU **99 %**, **41–45 FPS**, +1,2 GB | medium: Warm reflected light in shadows, walls and clothing are lighter |
| GI: cache of lights, surfs | `-gi 2` (need `-rt`) | work, **nighttime counters**; ≈2,1 ms. GPU, 127 W | work, **night-time counters**; GPU 81 %, 56–57 FPS, +1,0 GB | during the day like `-gi 1`, it is darker at night |
| Virtual shadow maps | `-vsm 1` | work, **on-screen counters always**; ≈1,7 ms. GPU, +530 MB | work, **counter**; GPU 81 %, **68 FPS**, +1,1 GB | shades of lamps, like `-rt` |
| Software traced shadows | `-rtsm 1` | **work**, artifacts not visible; ≈1,7–2,1 ms. GPU, 121 W | **work**, artifacts not visible; GPU 81 %, **67–68 FPS**, +0,5 GB | shadows of lamps without memory BVH |
| CMAA2 | `-aa 1` | **work**, noise-price | **work**, noise-price | small: slightly softer than the edges (PSNR 47–48 dB) |
| CMAA2 "ultra" | `-aa 2` | **left out**: the same as `-aa 1` | **left out**: the same as `-aa 1` | — |
| Traceability path | console `toggle pathtrace` | **partly**: A static world, without a hero, NPC, or animals; does not see the change of time of day. ≈5 ms GPU, 277 W | **broken**: rubbish, 1,4 FPS |  Ryzen - soft reflected light, but not suitable for play |

 `-vsm 1 -gi 2` on Ryzen also works: 136 / 142 FPS, ≈2,6 ms GPU, 173 W, +700 MB, with counters on the screen.

## Conclusion: What can be enabled by default

- **Mac — `-rt 1`.** This is the biggest visible difference on the list: shadows from light fixtures and no light through walls. Price is low: −4…5 FPS in the test environment +0,5 ms GPU, +0,9 GB. The code is ready: on Linux it is silent.  Mac mash shaders are turned off: on M1 they are only slower.
  - Candidate better - `-rtsm 1`: on M1 he gave the same shadows FPS increased (67–68 vs. 62), memory went +0,5 GB. But in `commandline.cpp` it is labeled "debug only" and only tested at two points. Before you make it silent, you need to inspect: rooms, moving light sources, combat.
- **Ryzen and other discrete GPU traced — `-gi 1`.** Of the GI variants, only he draws without debugging output. On 3080 he's worth it0,7 pr 1080pYou can see the warm reflected light. In the code it is marked `legacy`: Upstream develops `-gi 2`. On M1 GI you can't include GPU leans in 99 %.
- **`-aa 1` plugged in**, noise-price. The benefits are small. It turns off itself if `vidResIndex` ≠ 0.
- **Not yet:**
  - `-vsm 1`  `-gi 2` – Remove the counters from the screen first;
  - tracing path – no characters and time of day, on Metal it is broken;
  - `-aa 2` — flag-breaking.
- **For the Jivat solution or UE5.** Render functions mostly work on both machines. On 3080, the video card has a large margin: the frame of the test bench rests on the processor. Bottleneck — M1 Pro. The main gap with modern graphics is in the content: materials only have a diffuse texture (see below), and this cannot be corrected with render flags.

![Ryzen, town, noon](ryzen-city.jpg)

![Mac, city, 23:00: shadows from the lantern with `-rt 1`, `-vsm 1`, `-rtsm 1`;  Metal trace path broken](mac-city_night.jpg)

## Measurement method

- **Engine:** `main` on `f3751c1f`, RelWithDebInfo. Constructed with a ready-made CMake option `JIVAT_ENABLE_FRAME_PROFILE=ON` - it writes the time of each pass of the main cycle in the CSV (`common/frameprofile.*`). The engine code hasn't changed. Mac — separate assembly in the session work folder, Ryzen — `~/gothic-ai/render-features/build`.
- **Scene:** staff test bench (`JIVAT_BENCH`), scenario [`tools/rf.bench`](tools/rf.bench). Two dots, noon, game camera behind hero:
  - **township** — square at the gate to the upper quarter (`NW_CITY_MERCHANT_SHOP01_FRONT_03`, 0° view): stone, NPC, staircase, houses;
  - **farm** — lobart courtyard (`NW_FARM1_OUT_01`, 90° view): house with illuminated door, sheep, grass, distant view of the city.

  At each point: 6 with warming up, frame `<точка>_a`, **20 playtime**, frame `<точка>`, 90 synchronous frames via `rec`, then a 23:00 (`<точка>_night`) image – at night, shadows from torches and lanterns are visible.
- **Same conditions:**  1920×1080 pixel window (on Mac 960×540 points at Retina ×2), internal resolution 100 % (`vidResIndex=0`), HD textures, bridge to AI server turned off (`GOTHIC_AI=0`), sound turned off. One game to set up, a new process every time. The rest of the settings are from the `system/Gothic.ini` game: SSAO, water reflections and volume fog are included on both machines.
- **Ryzen:** RTX 3080 10 GB, driver 615.71.09, Vulkan, Xwayland, screen 1920×1080 at 200 Hz.  `gq` `quiet` Class Application: No One else was on the kernels.
- **Mac:** M1 Pro, macOS 27.0.1, Metal, power from the network, window in the background (`TEMPEST_BACKGROUND=1`). Before each launch, it was checked that there was no other game.

What did they think ([`tools/analyze.py`](tools/analyze.py)):

| The magnitude | Wherefore | What do you mean |
|---|---|---|
| **FPS** | pictures shown in the measurement window / wall time | how the game goes in the test environment |
| frame interval, median / p95 / p99 | start-up difference | smoothness; not in the tables, but in the `summary-*.json` |
| **GPU busy, %** | `nvidia-smi`  100 ms/ `ioreg` (`Device Utilization %`) every 200 ms, window average | video card load |
| **≈ GPU, ms/frame** | employment × window time / number of frames | how much GPU spends on a frame; on Ryzen - at the frequency that the driver chose (column "MHz") |
| memory GPU | `nvidia-smi memory.used` / `ioreg In use system memory` | how much does inclusion cost |
| PSNR to default | `ffmpeg psnr` picture-wise | ∞ — bytes per byte is the same, 70+ dB is the same pixels with noise, 25–45 dB is the visible difference |

**Limitations of method.**
- The test bench is in a fixed pitch of 33 ms, and the main cycle takes a step of world on each pass, even when GPU is still occupied with the previous frame. Therefore, FPS in the test environment is limited to the processor (5–7 ms step on Ryzen, 4–8 ms on Mac) and not equal to FPS live game. It is a good fit for comparison between the settings: the world and the camera are the same.
- Vulkan takes FIFO (vsync) mode: on Ryzen the ceiling of 200 Hz, it is not reached. On Mac, the median frame interval is held at 16,7 ms. FPS it consists of a step of world and expectation of GPU, so the difference in settings is better seen by employment GPU.
-  GPU counters are rough: `ioreg` gives torn values, `nvidia-smi` is the fraction of the time when at least one core worked. Numbers "≈ GPU, ms" – estimate, exact GPU-timers in the engine are not built-in.
- Synchronous frame via `rec` (render to texture, waiting for GPU, reading pixels) on Ryzen consists almost entirely of reading pixels (≈110 ms), on Mac — ≈45 ms. He did not enter the tables, raw numbers in the `summary-*.json`.

## What works by default

Without flags, the render is already delayed and quite modern, on both machines the same:

- G-buffer and delayed lighting;
- cutting off the invisible through HiZ: two passes of visibility compute (`visibility_pass*`, `shader/hiz`);
- sun shadows: two cascading maps 2048×2048;
- physical sky on LUT (transmission, multiple scattering, sky view), clouds, volumetric fog with sun rays (`zFogRadial=1`);
- SSAO (`zCloudShadowScale=1` in `system/Gothic.ini`; built-in Jivat silence includes it only on a discrete graphics card, that is, not on the M1);
- water reflection through SSR (`zEnvMappingEnabled=1`), autoexposure, tonmapping;
- bindless-resources (`-bl`, enabled by default).

The difference between the machines is in two flags, the silences are set in the `common/commandline.h`:

| | Ryzen (Linux, Vulkan) | Mac (macOS, Metal) |
|---|---|---|
| `-ms` smackshaders/mellets | **included** | switched off |
| `-rt` ray query: shadows of spot lamps by trace, shadows of the sun beyond cascades | **enabled** | switched off |

Everything else from the list below is turned off by default on both: `-gi`, `-vsm`, `-rtsm`, `-aa`, trace path (`toggle pathtrace` in console).

Materials have only diffuse texture: maps of normal, roughness and metallicity in shaders `shader/materials` no.

## Ryzen: number

One `quiet` request for all 12 settings, `default` repeated with second application: scatter **1 FPS**. FPS limited by the step of the test bench on the processor (`sim` ≈5,0–5,3 ms + write commands ≈1,6 ms), so the difference in settings is visible by GPU: occupancy, frequency and power. "≈GPU ms" - employment × frame interval, converted to 2100 MHz.

| Setting up | FPS township/farm | GPU, % | ≈GPU, MS at 2100 MHz, city/farm | MHz | Watt | Δ VRAM | PSNR  default: City day/night |
|---|---|---|---|---|---|---|---|
| default (`-ms 1 -rt 1`) | 140 / 145 | 38 | 1,4 / 1,4 | 1113 | 80 | +0 MB | ∞ / ∞ |
| `-ms 0` | 138 / 144 | 37 | 1,4 / 1,4 | 1153 | 80 | +2 MB | ∞ / ∞ |
| `-rt 0` | 139 / 145 | 35 | 1,2 / 1,3 | 1050 | 79 | −278 MB | 46 / 26 |
| `-ms 0 -rt 0` | 140 / 146 | 35 | 1,3 / 1,4 | 1133 | 80 | −266 MB | 46 / 26 |
| `-gi 1` | 138 / 143 | 37 | 2,2 / 2,0 | 1654 | 131 | +157 MB | 37 / 53 |
| `-gi 2` | 138 / 143 | 36 | 2,1 / 2,1 | 1686 | 127 | +71 MB | 35 / 32 |
| `-vsm 1` | 139 / 145 | 36 | 1,7 / 1,7 | 1377 | 86 | +532 MB | 35 / 32 |
| `-rtsm 1` | 139 / 143 | 34 | 1,7 / 2,1 | 1647 | 121 | −32 MB | 36 / 43 |
| `-vsm 1 -gi 2` | 136 / 142 | 40 | 2,6 / 2,6 | 1870 | 173 | +704 MB | 32 / 29 |
| `-aa 1` | 136 / 145 | 36 | 1,5 / 1,4 | 1188 | 80 | −0 MB | 48 / 48 |
| `-aa 2` | 140 / 144 | 36 | 1,4 / 1,5 | 1196 | 81 | +4 MB | 48 / 48 |
| `toggle pathtrace` | 131 / 146 | 77 | 5,7 / 4,2 | 1881 | 277 | +31 MB | 25 / 18 |

![Ryzen, township, 23:00](ryzen-city_night.jpg)

![Ryzen, farmhouse, noon](ryzen-farm.jpg)

![Ryzen: tracing path – no hero and NPC, 23:00 daytime picture](ryzen-pathtrace.jpg)

## Mac: number

Each setting is removed twice except for the trace path: its one pass took 211 s the. In the table is the average, the column "FPS by runs" shows both passes separately.

- **First pass** it was running while Mac was loading other people's builds: load average 33–38 on 10 cores.
- **Second** —  load 6–17 with the game itself. Load is recorded in `load.txt` of each run.

 FPS noise on Mac – up to 8–9 frames. `-aa 1`  `-aa 2` is drawn the same way, and in the first pass, 54 is given and 62 FPS.  GPU employment is repeated more precisely: ±3 p.p. The desktop (WindowServer, Claude) itself is occupied by the 4–24 % GPU. This proportion is included in the "GPU, %" and "≈GPU, ms" of all lines equally.  GPU memory on Mac noises within ≈0,2 GB: so much show `-aa 1` and `-aa 2`, which do not need memory.

The Mac trace run ended after the farm transition, with 0 code and no log errors. So there's only a city for him.

| Setting up | Runs | FPS township/farm | FPS run-through | GPU, % | ≈GPU, MS, town/farm | Δ memory GPU | PSNR  default: City day/night |
|---|---|---|---|---|---|---|---|
| default (`-ms 0 -rt 0`) | 2 | 62 / 62 | 63 · 60 | 69 | 11,2 / 11,3 | +0,00 GB | ∞ / ∞ |
| `-ms 1` | 2 | 55 / 55 | 55 · 55 | 67 | 12,5 / 12,0 | +0,39 GB | ∞ / ∞ |
| `-rt 1` | 2 | 58 / 57 | 59 · 57 | 68 | 11,7 / 11,9 | +0,88 GB | 46 / 26 |
| `-ms 1 -rt 1` | 2 | 48 / 49 | 49 · 49 | 65 | 13,8 / 13,0 | +1,21 GB | 46 / 26 |
| `-rt 1 -gi 1` | 2 | 45 / 41 | 43 · 43 | 99 | 22,2 / 24,2 | +1,22 GB | 36 / 26 |
| `-rt 1 -gi 2` | 2 | 56 / 57 | 55 · 58 | 81 | 14,6 / 14,1 | +0,99 GB | 35 / 25 |
| `-vsm 1` | 2 | 68 / 68 | 63 · 72 | 81 | 12,3 / 11,8 | +1,06 GB | 34 / 25 |
| `-rtsm 1` | 2 | 68 / 67 | 64 · 71 | 81 | 12,2 / 11,9 | +0,47 GB | 35 / 26 |
| `-aa 1` | 2 | 58 / 58 | 54 · 62 | 69 | 12,0 / 11,9 | +0,17 GB | 47 / 47 |
| `-aa 2` | 2 | 63 / 61 | 61 · 63 | 70 | 11,3 / 11,5 | +0,18 GB | 47 / 47 |
| `-rt 1` + `toggle pathtrace` | 1 | 1 / — | 1 | 98 | 700,7 / — | +0,75 GB | 9 / 9 |

![Mac, town, noon](mac-city.jpg)

![Mac, farmhouse, noon](mac-farm.jpg)

## Details

![Debugging meters: `-vsm 1` during the day and `-gi 2` at night, Ryzen, upper left corner, ×2](ryzen-vsm-counters.jpg)

![CMAA2: lamp-light, Ryzen, ×2](ryzen-aa-crop.jpg)

- **determinism.** The same render path gives the same images: `aa1` and `aa2` match bytes per byte `-ms 0` on Ryzen coincides with silence (PSNR ∞), `rt0` coincides with silence `classic`.  PSNR therefore shows the function, not the randomness of the scene.
- **Night for Ryzen.**  `-gi 1` has a night shot almost identical to silence (PSNR 53–55 dB), and `-gi 2` gives 32–36 dB: surfs noticeably darken the night scene.
- **Mac without `-rt`.** The light of point sources passes through geometry: the lantern at the stairs illuminates the ground behind the pole, there are no shadows. With `-rt 1`, `-vsm 1` or `-rtsm 1`, shadow appears (PSNR to default at night 25 dB).
- **Log.** There are no errors in `game.log` in any run. All games were released with 0 code, all except the trace path on Mac, reached the end of the script. The only noise is the MSL source of the mesh shaders at `-ms 1` on the Mac.

## Errors found (not corrected)

 1, 5 and 6 errors are later corrected in the [PR #227](https://github.com/kaifaty/GothicAI/pull/227). After editing, `-aa 1` and `-aa 2` images on Mac differ PSNR 45 dB, while two runs of `-aa 2` it 79 dB. The figures of this report have been removed before editing.

1. **`-aa 2` equal `-aa 1`.** `CommandLine::aaPreset()` in `common/commandline.h` return `bool`, and the preset number 2 turn into 1. CMAA2 "ultra" unattainable: `-aa 1` and `-aa 2` images match bytes per byte on both machines.
2. **`-vsm 1` and `-gi 2` draw debugging numbers in the frame.** These are three meters on VSM (day and night) and two on `-gi 2` (night), in the upper left corner, on Vulkan and on the upper left Metal. Numbers fall into the pictures of the test bench, that is, they are drawn in the frame itself, not in the interface. Where they come from, a quick search for shaders did not find.
3. **The tracing path on Metal gives away garbage:** a grid of green-orange spots instead of a scene 1,4 FPS.
4. **Tracing path on Vulkan doesn't see animated models:**  NPC and sheep are not in the picture. After `set time 23 0`, the picture remains daytime.
5. **Metal logs the source of each mesh shader.**  `mtshader.cpp` is `Log::d(msl)` for `Stage::Mesh` without a condition.  `-ms 1` to `game.log` to 24 000 strings MSL.
6. ** RelWithDebInfo Metal is silent about shader compilation errors.** Output error in `mtshader.cpp` is under `#if !defined(NDEBUG)`, and the assembly specifies `NDEBUG`. Shayder just throws it away `InvalidShaderModule`.

Not a mistake, but easy to get caught:
- CMAA2 silently switch off `vidResIndex` ≠ 0. Stand on Mac default `vidResIndex=2`So in the usual benches Mac AA never.
-  Jivat 's built-in silence includes SSAO only on discrete graphics card. We have it incorporating `zCloudShadowScale=1` in `system/Gothic.ini` games, on both machines.

## How to reproduce

The scripts lie in [`tools/`](tools/).

- Build: `cmake -S Jivat -B <build> -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DJIVAT_ENABLE_FRAME_PROFILE=ON`, on Ryzen — [`tools/build-ryzen.sh`](tools/build-ryzen.sh) through `scripts/gq run --class quick`.
- Ryzen: sources, HD texts, saves and files from `tools/` – in `~/gothic-ai/render-features/`, then
  `scripts/gq submit --class quiet --threads 28 --mem 8G --gpu-mem 6G --display --max 40m -- ~/gothic-ai/render-features/run-ryzen.sh <out> <rf.bench> <cfg-ryzen.txt>`.
- Mac: `BIN=<build>/jivat/Gothic2Notr tools/run-mac.sh <out> tools/rf.bench tools/cfg-mac.txt`. Before launch — `pgrep -fl Gothic2Notr`.
- Discussion: `python3 tools/analyze.py <out> city farm` → `summary.json` and table; `python3 tools/imgdiff.py <out> default city farm city_night farm_night` → PSNR; `uv run --with pillow python tools/sheets.py …` → snapshot; `tools/final_table.py` → table this report.
- In the settings file, the fields are separated by tab: tag, flags, console commands before the script. In the first run of Ryzen, the runner was disassembling a string through `read`, and the empty field of flags collapsed: `toggle pathtrace` went into the game's arguments. The tracing path had to be removed with a second application. In `tools/`, runners are already parsing a string through `cut`.

Raw runs are not included in git: video and PNG weigh around 400 MB. They are on Mac in the session work folder and on Ryzen in the session `~/gothic-ai/render-features/runs`. Summary of each run - [`summary-ryzen.json`](summary-ryzen.json), [`summary-ryzen-2.json`](summary-ryzen-2.json) (tracing path and repetition `default`), [`summary-mac-1.json`](summary-mac-1.json), [`summary-mac-2.json`](summary-mac-2.json).
