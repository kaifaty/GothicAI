# Piplin cache on the disk — 2026-11-03

Paragraph 2 of the table [research](README.md#3-what-do-we-do-for-the-best). Continuation of [base](baseline.md#first-frame-and-pipleines): there is the first frame of Ryzen ~1,2 with and ~50 graphics piplins after downloading; Vulkan  `VK_NULL_HANDLE` instead of cache, Metal compiled MSL at each start.

## Work completed

- **Vulkan.** One `VkPipelineCache` on the device (`gapi/vulkan/vpipelinecache.*`), it's all being taken `vkCreateGraphicsPipelines` and `vkCreateComputePipelines`.  `<JIVAT_BASE_CACHE>/derived/pipelines/vulkan-<vendor><device>.bin` file: its header (magic, vendor, device, driver version, API, `pipelineCacheUUID`, size, FNV-1a data), then the driver data, which is checked again `VkPipelineCacheHeaderVersionOne`. Mismatch, damage or driver failure – one `pipeline cache: ignored <файл>: <причина>` string and an empty cache.
- **Metal.** One `MTLBinaryArchive` per device (`gapi/metal/mtpipelinecache.*`). Render-  compute-PSO is first created from an archive of `PipelineOptionFailOnBinaryArchiveMiss`; when the pipiline functions are missed, they are added to the archive, and the state is created from it.  `metal-<хеш>.bin` file name – hash name GPU, OS version string, MSL version and archive format constant. Inside the archive, Metal checks functions by hashing their compiled code, so the modified shader simply misses, and the OS update changes the file name. Mesh-PSO they're. Each record builds a **new** archive from copies of all PSO descriptors of that session; their binaries are taken from a downloaded archive. The archive downloaded from the disk is never re-seriesed (why in the pixel section). Therefore, PSO, which was not in the session, fall out of the file and the next meeting again misses. File larger than 64 MB is discarded at start-up – it is insurance. The journal writes `hits/misses/failures` and `pipelines/lost`.
- **Recording.** Atomic: A temporary file next to you, then `rename`. The device writes cache when destroyed (net output) and once through 20 from the game after download (`common/mainwindow.cpp`) in the background stream so that after falling the cache remains. Unaltered Vulkan cache is not overwritten.
- **Location.** The directory defines the game before the device is created (`game/main.cpp` → `Tempest::Device::setPipelineCacheDirectory`): next to the derivative collision and path height caches, but without a base print - the key depends on the GPU and driver, not on the game data.  Tempest tools without this cache call do not include.
- **Disable switch.** `JIVAT_PIPELINE_CACHE=0` — without reading or writing (Vulkan again `VK_NULL_HANDLE`, Metal previous calls without archive). By default, enabled.
- **probe.** The new `convert` operation counts the conversion of SPIR-V → MSL to Metal, compare it to `library` (`newLibrary`) and `graphics`/`compute` (PSO).

Shaders, materials, view, order of loading and previous formats have not changed.

## Ryzen: loader / cold / warm

Ryzen 3950X / RTX 3080, Vulkan, `orig:NEWWORLD:par` via `scripts/loadprobe.sh ryzen` (`gq quiet` window 800×600), `RelWithDebInfo`.  `032e902a…` base, clear `JIVAT_BASE`; the cache roots are isolated: `~/gothic-ai/pipeline-cache/cache-1` … `cache-5`, each before the series is copied warm derivatives of the world (collision, path height), so the three conditions differ only by the piplein cache. Order in each repeat: off (`JIVAT_PIPELINE_CACHE=0`) → cold ( `derived/pipelines` directory removed) → warm (file recorded cold). The NVIDIA driver cache was not cleaned – as in the database, it was already warm, but time did not shorten. Median [ Minimum-Maximum ], **n=5** on condition; all 15 launches — exit 0. Data — [`pipeline-cache.csv`](pipeline-cache.csv).

| | Off | Cold | Warm |
|---|---|---|---|
| LA1 | 3.82 [3.21–7.60] | 3.98 [2.58–7.76] | 3.89 [3.07–8.60] |
| First present after load, MS | 1193.6 [1135.1–1213.6] | 1211.7 [1202.6–1226.6] | **149.3 [148.1–153.0]** |
| Load (`session_begin` → `session_end`), with | 6.45 [6.38–6.85] | 6.45 [6.35–6.87] | **5.23 [5.05–5.53]** |
| Graphics the first 10 with the load: count | 50 [50–50] | 50 [50–50] | 50 [50–50] |
| Graphics for the first 10 after load, MS | 1218.6 [1205.0–1236.5] | 1234.7 [1226.1–1249.5] | **62.5 [60.8–63.0]** |
| Compute from the beginning of the process load: count | 97 [97–97] | 97 [97–97] | 97 [97–97] |
| Compute from the beginning of the process to the end of load, ms | 2703.5 [2681.2–2734.4] | 2700.5 [2693.7–2783.7] | **175.2 [170.5–179.2]** |

- **First frame of −1,04 with** (−87 %): almost all 50 graphics pipiline first frames are taken from cache, 24 → 1,2 ms per piece.
- **Load −1,22 s.** 97 compute-pipelines compile the background stream `Shaders` (`common/graphics/shaders.cpp`), and the loading of the world is waiting for it: in off and cold, the journal writes `Shader compilation took: 2 seconds`, gap between `world_read_total` and `physics_static` — 1554 [1474–1611] ms cold and 1539 [1480–1594] sms off-against 228 [219–241] ms warm (n=5 each).  warm does not have this line: compilation is shorter than a second.
- **Cold no worse off** within the spread: create with an empty cache and write 3,27 MB for 4–13 ms when output.
- **File size** — 3 267 807 … 3 267 838 byte (+56 byte header), reading is included in the creation of the device.
- **Damage.**  `cache-2` overwrites 8 bytes in the middle of the file; next start: `pipeline cache: ignored …: checksum mismatch`, then `empty, will write`, the first present 1217.8 ms (as cold), exit 0, file rewritten when output (n=1).

## Frame: p99 run / fly, cache on and off.

`scripts/bench.sh streaming-flythrough`  Ryzen (`gq quiet`, build with `JIVAT_ENABLE_FRAME_PROFILE=ON`), comparison — `scripts/perf_report.py series --tolerance-ms 1.0`. **Off n=5, on n=5.**

-  1 (2026-11-03) Series: Cache Root `cache-1`, off1 → on1 → off2 → on2 → off3 → on3. On1 downloaded `3267815 bytes` and completed PSO flight (`saved 3294695 bytes`); on2  on3 downloaded it and didn't write anything.
-  2 (2026-11-04, in response to the review; final code:)cache root `fly`. First, warming up - flyby with an empty cache (`saved 3267800 bytes in 6 ms (play)`, `saved 3294680 bytes in 5 ms (exit)`), it does not count. Then off4 → on4 → off5 → on5. V on4 and on5 the cache did two checks over the entire flyby, both without a record `unchanged (play)` and `unchanged (exit)`.

| Pass | Off p99, ms (off1 / off2 / off3 / off4 / off5) | On p99, ms (on1 / on2 / on3 / on4 / on5) | Media off | Median on | Δ | Scatter off | Admission | Verdict |
|---|---|---|---|---|---|---|---|---|
| run | 15.994 / 15.942 / 15.278 / 14.794 / 15.961 | 15.255 / 16.043 / 16.037 / 14.928 / 16.052 | 15.942 | 16.037 | **+0.095** | 1.200 | 1.200 | pass |
| fly | 16.750 / 16.093 / 15.804 / 15.643 / 17.079 | 15.776 / 17.514 / 17.230 / 16.268 / 16.528 | 16.093 | 16.528 | **+0.435** | 1.436 | 1.436 | pass |
| LA1 beginning | 6.98 / 5.87 / 3.88 / 4.16 / 7.69 | 3.98 / 9.95 / 9.49 / 5.38 / 7.04 | | | | | | |
**Conclusion: It was load noise, not cache.** Primary 5+5 Δ fly +0,44 ms and Δ run +0,10 ms meet the strict threshold of 1,0 ms without extending the spread tolerance off.
- Series failure 1 (+1,14 pr 3+3) gave two on-launches at LA1 9,5–10.
- Under load, the same behavior is observed off5 at LA1 7,69 — 17,08 ms off1 at LA1 6,98 — 16,75 ms.
- At LA1 ≤ 4,2 off3, off4 and on1 give 15,80 / 15,64 / 15,78 ms – no difference.
- Cache during the flyby does not work: the file is read at start, then only background check through 20 s (`unchanged (play)`, it has `vkGetPipelineCacheData` on a separate stream) and check at the exit. The piplins that draw the frame, the same.
- There is nothing to look for in the frame: there is no lock on the creation of PSO with a warm cache - the Vulkan cache is internally synchronized, there are no locks on the path of creating it.

Failure during the 1: Mac disk for a minute filled up to 0 bytes (`No space left on device`; not our files in `/tmp` ~100 MB). Four runs fell before the game and were restarted, in the table only repeated.

## Pixels: frame off and warm cache

**How to compare.** Mac, Metal. The test bench of the first three `streaming-shots.bench` (`perf-market`, `perf-harbour`, `perf-forest`: `seed 73013`, 12:00, interface off, camera `cam hold`, `streaming wait` in front `shot`), 800×600, `NO_BUILD=1 BENCH_HOST=local scripts/bench.sh <стенд>`. Order: off1 (`JIVAT_PIPELINE_CACHE=0`), warm1 (archive downloaded  150 PSO hits,) off2 hits, and noise floor. PNG compared with Pillow/NumPy: SHA-256 RGBA and pixel maximum |Δ| via channels. LA1 in `session_begin`: 11.27 / 7.43 / 6.29.

| Point | off1 ↔ warm1 | off1 ↔ off2 |
|---|---|---|
| perf-market | **0 pixel**, SHA equal | 15 634 pixel (3,26 %), max 34 |
| perf-harbour | **0 pixel**, SHA equal | 424 245 (88,4 %), max 150 |
| perf-forest | **0 pixel**, SHA equal | 478 397 (99,7 %), max 165 |

The frames off and warm cache are byte the same at all three points. Off2 the off1 differs from the camera and foliage shift: the test bench is not strictly determined between launches, and the off2 went under a different load and twice as long. So the by-byte coincidence of off/warm is strong evidence, not the randomness of an empty scene. Slug off | warm — [`pipeline-cache-shots/`](pipeline-cache-shots/).

A pair of Vulkan (Ryzen, same test bench) were removed from the queue for the same reason - the start after many hours. On Vulkan, the cache according to the specification does not affect the result of the pipiline: the driver takes only the already compiled code of the same from it create info.

**Defect found along the way and its correction.** In the first version, the recording re-seriesed the same archive that Metal downloaded from disk and added new ones in that session PSO.
- During warm1, a recording via 20 from the game was triggered: `saved 26963920 bytes … (play, hits=150 misses=1)`. File grew from 5,3 to 27 MB for one new PSO ().
-  e2e `load_rewind` on this archive fell twice during recording: `Failed to generate machO … expecting 'fragment' stage in pipeline no. '145'`. The file remained the same - the atomic record worked.
- First tested the hypothesis about PSO without rasterization; it didn't work out, the error remained on the same number.
- With an empty archive, the same e2e recorded 5 590 544 byte (145 PSO) error-free. So, the re-seriesization of the downloaded archive with additions breaks, not some kind of PSO.

Correction – The record always collects a new archive from the session descriptors ("see What's done"). Checks on the final binar:
- photo booth on the archive from e2e: `loaded`, then `saved 5333424 bytes … (play, hits=138 misses=13 …, pipelines=151 lost=0)`;
- e2e `load_rewind` on this archive: `saved 5594720 bytes … (play, hits=138 misses=15 …, pipelines=153 lost=0)`, **4 check, 0 failures**;
-  warmshot2 (final binary) frames vs. off1 are also byte the same at all three points (LA1 5,36).

The price of this approach – PSO, specific to the script, rolled over: the test bench of images and e2e every time misses the 13–15 of "their" PSO, which fell out after someone else’s recording. In a typical game, one session covers almost all of the PSO of the world. e2e the game ends with a SIGTERM signal, without output, so the cache there saves the record via 20 from the game.

## Mac (Metal)

Apple M1 Pro, Metal, `RelWithDebInfo` (2 compiler), `NO_BUILD=1 scripts/bench.sh loadprobe-idle`, `orig:NEWWORLD`. Base and derivative caches - normal user caches (`~/.cache/gothic-ai/base`); beforehand cold catalogue `derived/pipelines` removed. `scripts/loadprobe.sh local` it was not good here: his `pgrep -fl Gothic2Notr` test was triggered by the command line of the next agent session, where the word is. The window was therefore checked separately: `pgrep -x Gothic2Notr` is empty and LA1 ≤ 8 before launch.

Waiting for windows:
- try 1 — 30 min, no windows (LA1 from 126 up to 10,8);
-  2 — 30 min, no window (minimum 24,5);
-  3 attempt – window through 10 min, off/cold/warm in a row;
-  4 — 10 min, no window (minimum 10,9);
-  5–6 attempts - window at once, five starts on the final binar.

LA1 below is what I saw in the game `session_begin`. Before the start, all were ≤ 8, but off3, warm3 and warm7 to `session_begin` came out behind the top 8.  1 Binary - First Measurement;  2 binary – (final divided recording lock and log entry reason; the way of creating PSO is the same). Data — [`pipeline-cache-mac.csv`](pipeline-cache-mac.csv).

| Running | Binary | LA1 | First present, ms | Load, with | `library`, ms | `convert`, ms | Graphics PSO, ms | Compute PSO, ms | Archives hits/misses |
|---|---|---|---|---|---|---|---|---|---|
| off3 | 1 | 9.10 | 34.8 | 6.87 | 55.3 | 316.7 | 11.2 | 27.5 | — |
| cold3 | 1 | 6.69 | 30.9 | 5.82 | 43.6 | 342.4 | 14.3 | 44.7 | 7/143 |
| warm3 | 1 | 12.20 | 22.7 | 6.06 | 13.1 | 256.1 | 3.3 | 6.2 | — |
| warm5 | 2 | 5.25 | 26.5 | 7.03 | 133.2 | 319.1 | 6.2 | 25.7 | 150/0 |
| off6 | 2 | 5.07 | 31.0 | 5.21 | 12.7 | 268.0 | 12.0 | 19.6 | — |
| warm6 | 2 | 5.61 | 24.1 | 5.03 | 17.5 | 334.8 | 5.0 | 14.0 | 150/0 |
| off7 | 2 | 4.76 | 25.2 | 5.85 | 18.1 | 411.6 | 3.8 | 12.8 | — |
| warm7 | 2 | 8.42 | 25.4 | 4.97 | 13.7 | 268.9 | 5.9 | 8.9 | 150/0 |

Counters: 292 of `newLibrary` call and as many translations 53 graphics and 97 compute PSO in all launches. Time from the beginning of the process to 10 after load. Hits/misses printed at recording and when exiting only on a binar 2;  warm3 has no string because the archive has not changed.

Summary, median [min-max]:
- **Off, n=3:** first present 31.0 [25.2–34.8] ms PSO (graphics + compute) 31.6 [16.6–38.7] ms.
- **Warm, n=4:** first present 24.8 [22.7–26.5] ms PSO 16.9 [9.5–31.9] ms.
- **Cold, n=1:** first present 30.9 ms, PSO 59.0 ms.

Conclusions:
- **What's expensive on Mac now.** The Metal (`com.apple.metal` in `DARWIN_USER_CACHE_DIR`, `libraries.data` and `functions.data` files) is already warm from the previous builds with the same shaders. Therefore, the compilation is cheap: `newLibrary` 13–55 ms on the 292 library (one 133 ms emission) PSO – tens of ms on 150 pieces. The most expensive ** SPIR-V → MSL in SPIRV-Cross: 256–412 ms** at every start. Piplin Cash doesn't touch him.
- **What gives the archive with a warm system cache.** All right 150 PSO file-driven (`150/0`). Winnings: around 15 ms PSO and around 6 ms of the first frame, and the ranges off and warm overlap. Load does not change markedly (≈5,0–7,0 with n ≤ 4 and LA1 to 12).
- **Cold start 17 from base** this measurement is not replicated. This requires an empty Metal system cache, which is common to all user processes; we didn't erase it. If the system cache is empty or ejected, the archive still removes the compilation of PSO, but not the compilation of MSL → AIR in the file `newLibrary`.
- **Cold off:** PSO 59 ms vs. 39 because functions are first compiled into an archive.  447 ms is also gone when you go to the 5,3 MB archive record. Recording via 20 from the game is in the background stream under a shared lock: the search for PSO at this time is not waiting, only new additions are waiting.

##  SPIR-V → MSL to Mac: the initial data for the following PR

 2026-11-04 solution: translation cache is a separate task and a separate PR, this one is not included. Below is where to start.

- **How many.** The `convert` operation covers all `spirv_cross::CompilerMSL` in the `MtShader` (`gapi/metal/mtshader.cpp`):  SPIR-V parsing, options, `compile()`, parsing of bindings. In 8 launches, Mac — **256–412 ms. CPU to launch**, the median is 318 ms on **292 shader** (≈ 1,1 ms per shader). For comparison, in the same launches `newLibrary` is 13–55 ms, all PSO together – 10–59 ms.
- **When.** 290  292 transfers end before the end of the loading world (`load_end`), and 2 - in the first 10 after it. `Shaders::Shaders()` it translates only `bink` and `downscale` simultaneously, the rest is in the background stream `Shader compilation` (`common/graphics/shaders.cpp`).
- **Waiting to load.** On Mac with a warm system cache Metal - almost no.  `world_read_total` → `physics_static`, where Ryzen shows the expectation of compilation, Mac is larger than the very stage of physics of all the data  14–75 ms (8 launches), and `Shader compilation took` string is not: background compilation fits less than in 1 s So, the translation loads CPU during start and load, but in the critical download path now almost does not fall. Otherwise, it can be with a cold Metal system cache, when `newLibrary` on the same stream becomes expensive: it is worth checking in the same task.
- **What to cache.**  MSL text and what the translation gives besides it: `mslBinding`, `mslBinding2`, `mslSize` for push constants, merging of identical bindings, `bufferSizeBuffer`. The key is a hash SPIR-V, options `CompilerMSL` (version MSL, `argument_buffers_tier`, `r32ui` alignment and other fields from `MtDevice::prop`) and version SPIRV-Cross. It's a new file format.
- **How to take it.** `convert` in the probe 256–412 → about 0 ms with a warm cache;  off/warm pixels are equal by by byte, as in this PR.

## Selection of mechanism Metal

 **`MTLBinaryArchive` for render- and compute-PSO** selected, libraries remain on the system cache Metal.

- **Why not compiled cache `.metallib`.**  Metal does not have a public API, which stores a library collected from the source code while running. `newLibrary(data)` reads only ready-made `.metallib`And it can only be done `xcrun metal` from Xcodewhich the player does not have. `MTLDynamicLibrary::serializeToURL` it is not suitable: there are no `vertex`/`fragment`/`kernel` functions in a dynamic library. The system takes the same MSL recompile from `libraries.data`, as can be seen from 55 ms on the 292 library.
- **Why the Archive.** It is the only public GPU binaries disk cache that the PSO binaries manage. It does not depend on the displacement of the common system cache. The modified shader gives a different function and just misses; OS update changes the file name. The `FailOnBinaryArchiveMiss` miss is cheap, and when you add a function, you compile once to the archive, then the state is taken from it.
- **What is the cheapest thing to do is take time off Mac.** This is not a compilation, but SPIRV-Cross: ~0,3 s CPU at every start. This is a separate task (section above).

## Checks

-  Mac `Gothic2Notr` (`scripts/build-engine.sh`, 2) is built on the final code.
- Build Linux on Ryzen via `gq`: final code (committee `8bac755`, after it changed only reports) – complete reassembly of the engine, 389 goals, configure + build 131 s, without errors. Earlier, the first version and the version with a shared lock were assembled via `gq`; in between, the final Vulkan files were checked `g++ -fsyntax-only`.
- `python3 scripts/check.py run` — 85 passed, 121 subtests; after-merger `main` — 86 passed, 124 subtests. The Mac assembly on the fused tree also passed. Modified C++ test files are not selected; script tests selected.
- e2e `load_rewind` on Ryzen (Vulkan, `SCENARIO=load_rewind scripts/ryzen.sh e2e`, 2026-11-04 after waiting in line:) **4 check, 0 failures, exit 0**, 47 s.  `empty, will write …/vulkan-000010de00002206.bin`, then `saved 3267835 bytes in 5 ms (play)` – recording via 20 from the game; e2e the game ends with SIGTERM, no exit. Prior to that, while Ryzen was busy, e2e had four Mac runs: the first run was 4/4 with a failure to record the archive Metal; the second is the same after the first, incorrect correction; the third one, with an empty archive, 4/4;  4/4, the archive recording was completed.
- Damaged Vulkan file – silent miss, one line, overwrite (section Ryzen).

## Open questions

- **Transfer PSO between scripts to Metal.** The file contains PSO of the last recorded session. Combine with PSO previous sessions without reseries downloaded archive can only be if you store the descriptors themselves (Metal 4 for this is available `MTL4PipelineDataSetSerializer`). Price now - 13–15 misses, tens of milliseconds.
- **Translation cache SPIR-V → MSL to Metal** — as follows PR: [msl-cache.md](msl-cache.md).
- **Cold start Mac (17 with base).** Check the contribution of the archive with an empty system cache Metal can only be done by erasing the user's `com.apple.metal` cache, the user decides.
- **Mesh-PSO on Metal**  Mac mesh Shading is turned off by default (`commandline.h`), `addMeshRenderPipelineFunctions` is not checked.
- **`scripts/loadprobe.sh local`**  Mac is busy as long as any session of an agent whose command line is active is alive `Gothic2Notr` (`pgrep -fl`). Corrected to [next PR](msl-cache.md): the check is on `pgrep -x Gothic2Notr`.
