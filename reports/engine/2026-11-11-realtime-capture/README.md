# Real-time recording of the video Ryzen: 2026-11-11

Purpose: The booth writes a 1920×1080 video in real time on Ryzen (Vulkan, RTX 3080) so that the videos judged on the view show the download and streaming at the player's pace. Before editing, the recording was in 31–34 % real time: background loading of textures received three times more wall time per second of the game, and the loading looked better than in the game.

Acceptance: the same video is written with `speed` from 95 % and the lag is less than a second three times in a row;  `streaming-shots` stop frames match with `main` bytes per byte;  Mac (Metal, `h264_videotoolbox`) pathway works.

## Outcome

- **The main reason is reading a frame from non-cache memory.**  `readPixels` buffer was in `HOST_VISIBLE` memory without any `HOST_CACHED`. On a discrete card, this is write-combined memory: the processor reads it slowly, and the `memcpy` 8 MB of the frame occupied 24–38 ms (200–300 MB / s). Read buffers now ask for `HOST_CACHED` first, the frame buffer gets its memory page, and `readPixels` keeps it at the device between calls: `memcpy` — 0,5–0,6 ms.
- **Second, highlight the picture of the frame every step.** As reading accelerated, the focus came on the 1920×1080 image in `Renderer::screenshoot` (average 19 ms before 27) and its release via `Resources::resetRecycled` (14 ms, on average, up to 22). In the run to editing, the selection of the picture took 0,03 ms; why the allocator's single-slot cache stopped covering it, I didn't find out. The frame is now drawn in the same picture (`MainWindow::captureImage`), and the `vkAllocateMemory`/`vkFreeMemory` counters show zero calls per frame.
- **Result:** 99 % real-time and 0,6–0,7 lag on the 127-second video, three times in a row; the frame step is exactly 33,3 ms, of which 18 ms of stock goes to sleep to the wall clock.
- **The x264 encoder also fits by default, but with a margin close to the side:** 96 % and the 4 lag with. For rollers on Ryzen — NVENC.

## Measurement method

Video - `city-run-clip.bench`: seed 73030, `cheat god`, noon, no overlay and no interface, camera after hero; `rec city-run`, `route 500 NW_CITY_MERCHANT_TRADE_04 NW_CITY_HABOUR_BENCH_01 NW_FOREST_PATH_16`, `stop` — 3809 HR, 127 from the game.  x4 (Texture Set Stress Set of Work on Texture Levels, [report](../2026-11-10-texture-mips/README.md)).

```bash
JIVAT_BASE=<t4-base> JIVAT_BASE_CACHE=<t4.cache> JIVAT_CONTENT= JIVAT_TEXTURES= \
JIVAT_BENCH_REALTIME=1 "JIVAT_BENCH_ENCODER=-c:v h264_nvenc -preset p4 -b:v 24M" \
TEMPEST_WINDOW_SIZE=1920x1080 BENCH_HOST=ryzen RYZEN_BENCH_CLASS=quick scripts/bench.sh city-run-clip.bench <out>
```

 `quick` class, no window: machine divided by other applications `gq`. Timers (not found in PR) were placed around each stage of the shooting, inside `VulkanApi::readPixels` and `Renderer::screenshoot`, around the allocation and release of memory in the film `VAllocator::Provider`; average for each 150 frames of shooting in `game.log`.

## Stages of frame, MS

Average windows 150 frames without the first (in the first — overclocking recording), in brackets — the spread of average windows.

| Stage | edited (t1) | reading cache and its buffer (t2) | final (t3) |
|---|---|---|---|
| `readPixels`: sending a copy and waiting | 1,5 (0,8–2,1) | 0,7 | 0,7 |
| `readPixels`: `memcpy` buffered | **30,4 (23,8–38,2)** | 0,8 (0,5–1,1) | 0,6 (0,5–0,6) |
| `screenshoot`: picture-making | 0,03 | **19,0 (6,6–27,3)** | 0,00 |
| `screenshoot`: command | 2,8 | 7,2 (3,1–13,1) | 2,6 |
| `screenshoot`: waiting GPU | 3,4 | 1,7 | 1,7 |
| `TestBench::capture` (metrics, copy in `VideoPipe`) | — | 1,5 | 1,0 |
| `resetRecycled` (release) | — | **14,2 (5,2–21,8)** | 0,02 |
| `tick` sleepless | 6,1 | 7,3 | 4,9 |
| sleep-time | 0 | 0 | 18,0 |
| full-frame | ≈51 | 58,1 (30,2–84,4) | **33,3** |
| speed of recording, lag | 65 %, 66 s | 57 %, 95 s | 99 %, 0,6 s |

 t1 has a line of the journal that has broken in length, so there are no sums in stages in it; frame step counted from speed. Runs before editing in one queue gave 27–70 % ([brief](#wheres-the-challenge)), so that you can only compare the speed between runs roughly; the stage inside the shooting from the neighbors depend little.

Reading in t2 and t3 comes from  4 RTX 3080 (`HOST_VISIBLE | HOST_COHERENT | HOST_CACHED`),  8 294 400 byte buffer, own page.

## Confirmation

| Run | encoder | `speed` | Lag behind | Staffing |
|---|---|---|---|---|
| f1 | `h264_nvenc -preset p4 -b:v 24M` | 99 % | 626 ms | 3809 |
| f2 | same | 99 % | 698 ms | 3809 |
| f3 | same | 99 % | 725 ms | 3809 |
| fx264 | `libx264 -preset veryfast -crf 18` (default) | 96 % | 4074 ms | 3809 |

All four videos - 1920×1080, 3809 frames, h264.

Stop frames `streaming-shots` (1920×1080, Ryzen, `quick`), `main` 8e59d13aa branch, [`shots_diff.py`](../2026-11-03-streaming-optimisation/shots_diff.py):

| Pair | market | harbour | forest | island | market-teleport |
|---|---|---|---|---|---|
| 1 | 3 px, max 1 | 29 px, max 1 | 1 px, max 1 | 35 px, max 2 | 0 |
| 2 | 0 | 0 | 0 | 0 | 3 px, max 6 |

Every dot gives 0 px at least paired `main` a a branch of four runs a (`--all-pairs`): market and harbor `main` 1 branch 2, timber 1 ↔ `main` 2teleporter, couple 1. The same residue is between runs of one binary `main` 1 ↔ `main` 2  35 px, branch 1 branch 2 - harbor 29 pxteleport 3 px. It is known for [repeater](../2026-11-10-still-shots-repeat/README.md) (under load - 0–3 market, 0–23 harbor, 0–2 forest, island 1–39 px). For stop frames, the edit changes only the type of memory through which the frame is copied, and the copy of bytes in bytes; the image is only reused when `JIVAT_BENCH_REALTIME`.

Mac (M1 Pro, Metal, `-c:v h264_videotoolbox -b:v 24M`, `TEMPEST_WINDOW_SIZE=1920x1080`, Mac loaded with other sessions:)short run market → harbor – 532 frame 1920×958 (window limited by screen), and 3 with interface (`ui on`, `screenshotWithUi`) — 90 frames 3840×1918; both h264 videos, whole frames. The rate at loaded Mac — 78 % and 40 %; the goal of this work is Ryzen, on Mac the pace was not measured.

## What's changed

- `lib/Tempest/Engine/gapi/vulkan/vallocator.cpp`: `BufferHeap::Readback`  `HOST_VISIBLE | HOST_CACHED` asks, without them - the former `HOST_VISIBLE`; the transmission buffer from 1 MB is its page, not the default 128 MB page that lived and died with it.
- `lib/Tempest/Engine/gapi/vulkanapi.cpp`, `vulkan/vdevice.h`: `readPixels` holds an intermediate buffer at the device (under the mutex) and recreates it only for a larger frame.
- `common/graphics/renderer.*`, `common/mainwindow.*`: `screenshoot` and `screenshotWithUi` take a picture of the previous call and draw it if the size matches; when filming, `MainWindow::render` stores it in `captureImage`.

DirectX 12  Metal is still intact: on Metal, the frame is still read through the new texture and `getBytes`.

## Where's the challenge

Work on texture levels by size on the screen is taken by the roller of the city race on the set x4. Recording was three times slower than real time, so background downloads received three times more time, and the download in the video looked better than in the game. Six records and a pair of 11 measurements in November excluded the encoder (NVENC instead of x264 — 26 → 34 %) and the window (with and without a window — 31–34 %); replacement of the memory type without the rest gave in one pair of 24,5 ms vs. 32 ms with the inverse difference in the overall rate and remained unproven.
