# Translation cache SPIR-V → MSL to Mac — 2026-11-05

Continuation [piplin](pipeline-cache.md#spir-v--msl-to-mac-the-initial-data-for-the-following-pr). There Mac the most expensive part of the start was the translation 292  SPIRV-Cross shaders in `MtShader`: 256–412 ms CPU at each start. Compilation of `newLibrary` and PSO with a warm Metal system cache cost tens of milliseconds.

## Work completed

- **Cash on the disk** — `gapi/metal/mtshadercache.*` in Tempest. One `<JIVAT_BASE_CACHE>/derived/msl/msl-<хеш>.bin` file per set of translator options. The device reads it when creating: 215 shaders, 2,16 MB, 3–13 ms.
- **What's stored.**  MSL, `needs_buffer_size_buffer` and the final binding table after the same merger: the number of the original reference reflection, `mslBinding`, `mslBinding2`, `mslSize`. The remaining binding fields (`layout`, class, stages, dimensions, `spvId`) are taken from fresh shader reflection, as before. Recording is found on two 64-bit hashes SPIR-V with different seed and size SPIR-V.
- **Key to the file.**
  - Translator version: In a CMake configuration, it counts the SHA-256 of all `thirdparty/spirv_cross/` source code and the code that sets options and reads anchors (`mtshader.cpp`, `shader.cpp`, `shaderreflection.*`). Editing any of these files restarts the configuration (`CMAKE_CONFIGURE_DEPENDS`) and gives a new file name. You do not need to manually upgrade the version.
  - Options `CompilerMSL`, depending on the device: platform, version MSL, `argument_buffers_tier`, `runtime_array_rich_descriptor`, `readwrite_texture_fences`, `r32ui` alignment and its constant number.
  - The magic of the format in the title.
- **Translator's version unknown** (build without define `TEMPEST_MSL_TRANSLATOR`, i.e. not through CMake Tempest) - cache turned off, one line `msl cache: off (translator version unknown in this build)`.
- **Refusal is quiet.** No file, other magic, size, checksum of the body, key or go beyond the boundaries of the record – one line of `msl cache: ignored <файл>: <причина>`, empty cache and live translation. If the record does not converge with the reflection of the shader (number of bindings, numbers), this is a mistake.
- **Recording.** Temp + rename with the piplin cache: once via 20 from the game in the background (`Device::savePipelineCache`) and when exiting. It's only written when you miss. Only shaders of this session go into the file, so it doesn't grow from shader edits.
- **Switches** (`game/main.cpp`):
  - `JIVAT_MSL_CACHE=0` — without reading or writing, regardless of `JIVAT_PIPELINE_CACHE`;
  - `JIVAT_MSL_CACHE_CHECK=1` — on each hit, the shader is translated anew, the text of MSL, flag and **everything** of the final binding fields are compared. Any difference between `msl cache: MISMATCH for shader "<имя>" (…)` and the journal `abort()`; number of entries is written in a row `msl cache: saved|unchanged (…, verified=N)`.
- **probe.** `convert` when hit, measures the search in the cache (SPIR-V hash and a copy of the record). New `[loadprobe-shaders] compile_ms=` strings (all background `Shader compilation` stream) and `wait_ms=` strings (how much `Shaders::inst()` call this stream was waiting for) `JIVAT_LOADPROBE=1`.
- **`scripts/loadprobe.sh`.**  Mac employment is checked by `pgrep -x Gothic2Notr`, not `-f`: the previous test was triggered by the command lines of the agent sessions where the word is used ([open-ended past PR](pipeline-cache.md#open-questions)). `LOADPROBE_LA1_MAX` (8) raises the LA1 threshold for runs marked with noisy.

Vulkan the cache does not touch: on Linux define, the translator version is not set, and `mtshadercache.cpp` is compiled empty under the code `TEMPEST_BUILD_METAL`. Shaders, view, translation itself and its options did not change: the translation code was transferred to the `translate()` function unchanged, only the reference number was added during the merger.

## Selection of mechanism

Selected **(a)cache on disk during operation**.

- **(b), translation during assembly, not suitable**, because the set of options is not small and not known in advance:
  - version MSL depending on the version macOS (now 2.x–3.2 newer);
  - Tier2  rich descriptors are family dependent GPU;
  - `r32ui`-the alignment is from GPU, and only when MSL < 3.1.
- **What would it cost to assemble.** I would have to:
  - run SPIRV-Cross as a host tool in the build graph;
  - build on 2,2 MB MSL for each option;
  - keep a live translation for the different machines.
  
  The developer’s Mac would only match his own version.
- **First start price at (a)** — one live translation (cold ≈ off by measurement below) and recording 2,2 MB in the background for 2–238 ms. At the first start, the player’s Metal system cache is also cold.  `newLibrary` then costs seconds, not hundreds of milliseconds (off2 emissions below), and translation is a small fraction of that price.

## Mac: off-probe / cold / warm

Apple M1 Pro, Metal, `RelWithDebInfo`. `scripts/loadprobe.sh local orig:NEWWORLD:par` with `NO_BUILD=1`. Piplin cache and derivative cache of the world - ordinary, custom.

Conditions:
- **off** — `JIVAT_MSL_CACHE=0`;
- **cold** —  `derived/msl` directory removed before launch;
- **warm** — file recorded cold.

Order in repetition: off → cold → warm.

**Noisy.** Quiet window (no other game and LA1 ≤ 8) for 40 minutes waiting was not found LA1 on Mac he was in the hundreds, and once he came to 1000In a few seconds, it fell to 0–6. The brief runs were held at any LA1 (`LOADPROBE_LA1_MAX=100000`), but strictly one game on the Mac. It worked n=5 conditionally.  1 binar - reruns 1–3;  2 binar – 4–5 repeats, only lines added to it `[loadprobe-shaders]`. Data — [`msl-cache-mac.csv`](msl-cache-mac.csv).

| | Off | Cold | Warm |
|---|---|---|---|
| LA1 in `session_begin` | 676 [200–1024] | 776 [623–881] | 744 [657–994] |
| **`convert`, ms (297 calls)** | 559 [393–1871] | 650 [372–1462] | **10,7 [8,3–20,6]** |
| `library` (`newLibrary`), ms | 73 [66–183 989] | 134 [69–185] | 37 [20–266] |
| Stream `Shader compilation`, ms (binary 2, n=2) | 496 / 417 | 492 / 1307 | 172 / 94 |
| The download was waiting for this stream, (MS binary 2) | 0 / 0 | 0 / 0 | 0 / 0 |
| `world_end`, with | 11,6 [6,1–189] | 11,2 [4,5–30,7] | 6,1 [4,5–34,4] |
| `session_end`, with | 17,6 [10,9–200] | 18,9 [8,1–56,0] | 13,5 [7,1–46,3] |
| Cache hits/misses | — | 82 / 215 | 297 / 0 |

median [min-max]. "In" cold 82 hits, re-creating the same shaders in the same session; unique shaders 215.

What do you see:
- **`convert` almost completely:** 559 → 10,7 all five warm 8–21 ms at LA1 650–1000. No load, according to the previous report, off cost 256–412 ms.
- **The Critical Path.** In the 2 binar, a `Shaders::inst()` call never waited for a background stream - in none of the six runs (there is no `wait_ms` string). The stream ends before the download needs shaders, even under the LA1 520–710. So, with a warm system cache Metal **gain load-wall ≈ 0**: 0,3–0,5 is removed from CPU of one core, which during boot runs parallel to reading the world. Load  `world_end` under such load noise is much stronger than this difference, so the number on the wall is not shown here.
- **When translation gets into a critical path.** off2: `newLibrary` 184 s, `Shader compilation took: 171 seconds`, gap `world_read_total` → `physics_static` — 158 s loading to `world_end` — 189 s  Metal system cache did not respond, probably due to a stampede in `MTLCompilerService`  LA1 1024. This is what the series looks like: 156, LA1 161. Then the shader flow is the entire critical path, and the translation goes into it completely: the cache removes 0,4–1,9 s (all `convert` under load) of many seconds or minutes. The main price of such a start is `newLibrary`, it does not touch this cache.
- **The goal of the 1 step (loading Mac ≤ 4 s)** this PR is not achieved: with a warm system cache, translation is not on a critical path. Best `world_end` in the series: 4,46 s (warm4) and 4,48 s (cold4) LA1 620–660. There are no quiet runs for comparison with the base.

## Equivalence

- **Full start NEWWORLD with `JIVAT_MSL_CACHE_CHECK=1`** (check1, LA1 906). Downloaded 215 shaders, `unchanged (play, hits=297 misses=0, verified=297)`, `MISMATCH` — 0. On each of the 297 hits, the MSL text, the `buffer_size_buffer` flag and all final binding fields coincided byte with the live translation.
- **Stand of three dots with the same flag** (pixel-point). The test bench file contains 219 shaders: four added test bench. `verified=299`, there's no discrepancy.
- **The verification mechanism.** In the corrected checksum file, the first entry received the modified MSL (text line translation → space). Start with the flag gave `msl cache: MISMATCH for shader "main.vert" (msl differs, bindings same, buffer size buffer same)`, then `SIGABRT` in `MtShader::MtShader` (crashlog in Q `game.log`). The test bench fell with "scenario did not finish", `loadprobe.sh` - with non-zero code.
- **Damage.** 8 byte in the middle of the file overwritten. Next start: `msl cache: ignored …: checksum mismatch`, then `empty, will write`, `saved 2160212 bytes … (play, shaders=215 …)`; play-off, exit 0.

## Pixels: frame off and warm cache

Stand - the first three points of `streaming-shots.bench` (`perf-market`, `perf-harbour`, `perf-forest`), the same as in the [piple-cache report](pipeline-cache.md#pixels-frame-off-and-warm-cache): `NO_BUILD=1 BENCH_HOST=local scripts/bench.sh <стенд>`, 800×600. Runs: off1, warm1, off2, then check1, warm2, off3, warm3 (LA1 at launch 370–770); late-couple offq1, warmq1. Comparison: RGBA via Pillow/NumPy, the proportion of pixels with |Δ| > 0 over any channel; pair — [`msl-cache-pixels.csv`](msl-cache-pixels.csv).

| Point | off   warm (9 pairs) | off   off (3 pairs) | warm ↔ warm (3 pair) |
|---|---|---|---|
| perf-market | 10,6–78,5 %, max 34–82 | 63,4–75,3 %, max 44–63 | 68,2–74,0 %, max 60–82 |
| perf-harbour | 17,3–61,0 %, max 30–94 | 57,9–63,2 %, max 57–98 | 57,7–59,8 %, max 64–76 |
| perf-forest | 37,4–71,1 %, max 81–103 | 33,4–71,5 %, max 98 | 28,6–46,1 %, max 90–103 |

**There's no coincidence in any pair including off   off and warm ↔ warm.** Under load, the test bench is not deterministic between launches. The difference is a slight noise throughout the frame and a shift in the shadows and glare of the lantern. Its distribution in pair off ↔ warm same as in pairs of the same mode. In the past PR with LA1 6–11 pair off warm it's a match, and off off - no. The requirement of the brief for byte identical frames in this window is not fulfilled. The argument for the same pixels is a byte coincidence of MSL and bindings on all 299 shaders of the test bench: Metal receives the same source text, which means that it builds the same libraries and sets the same values PSO.

**Quiet couple.** After 70 the window came in for a minute offq1 with LA1 7,44 and warmq1 with LA1 8,00. The same divergence: perf-market 71,7 %, max 60; perf-harbour 60,1 %, max 78; perf-forest 50,7 %, max 131.  perf-market average |Δ| — 1,3 level;  4 levels differ from 3,4 % pixels, more 8 — 0,33 %. This is noise in 1–2 level throughout the frame, not the difference of any material or passage. Quiet couple off ↔ off I didn’t get it off: the window closed.

**Why the test bench stopped matching: probably, TAA.** TAA by default (#852) injected after the piplein cache pairs have been filmed. The Holton projection shift and the accumulated history depend on how many frames and with what steps it took to `shot`, and this varies from launch to launch. Testing: one point (perf-market) with `JIVAT_TAA=0` (in `render: taa = 0`), quiet window: offt1 at LA1 6,53, warmt1 at LA1 6,25 (warmt1 — 219 shaders from the cache 299 hits). The difference dropped from 71,7 % pixels to **17,3 %**,  |Δ| - from 1,3 to 0,36 level  4 levels are higher than 0,56 % pixels (2 710), max 71. There is no coincidence without TAA. The remainder is not smeared on the frame, but sits in separate places: NPC at the counter, tree foliage, the angle of the lantern shadow and weak ripples on the pavement. It is the animated content of the scene, not the difference between the material or passage. **Receiving pixels** therefore, it is based on two arguments: the byte coincidence of MSL and bindings on all 299 shaders of the test bench and that the spread off, warm is not more than the spread off, off, off.

## e2e

`SCENARIO=load_rewind NO_BUILD=1 scripts/e2e.sh` on Mac (LA1 ~540): **4 check, 0 failures**, rc=0. In the game log: `msl cache: loaded … (219 shaders in 13 ms)`, `unchanged (play, hits=299 misses=0)`.

## Checks

-  Mac `Gothic2Notr` (`scripts/build-engine.sh`, 3) assembly: Complete, then incremental after probe lines; without errors and new warnings.
- Build Linux on Ryzen via `gq` (`quick`, 12 streams) copy of the tree: first version - configure + build Gothic2Notr for 157 s; final code (with probe lines in `shaders.cpp`) — 37 with ccache. No mistakes; define `TEMPEST_MSL_TRANSLATOR`  `build.ninja` is not available (Vulkan cache is not available).
- `python3 scripts/check.py run` — 86 passed, 124 subtests (selected `scripts/tests/test_ryzen.py` by reference to `game/main.cpp`).

## Open questions

- **Pixels by chance.** The three-point test bench is not deterministic between launches. The main reason, probably TAA (#852):  `JIVAT_TAA=0` pair difference drops from 71,7 to 17,3 % pixels. Remainder – animated NPC, foliage and shadows. To return the test bench by-byte reception, you need TAA off and freeze animations and wind for a while `shot`; it's a separate task.
- **Quiet load numbers.** n=5 stripped LA1 200–1024.  off/cold/warm series at LA1 ≤ 8 should be repeated when Mac is released.
- **Cold system cache Metal**  Mac is the main threat to start: when `newLibrary` misses, the loading is waiting for the flow of shaders of the minute (off2). This can only be removed by transferring the MSL → AIR compilation from the critical path or from the start: warming up, lazy creation, `.metallib` when assembled through the `xcrun metal`. It's a separate task.
- **Reflection in the base `Shader`** (`spirv_cross::Compiler` for anchors and) vertices inputs, SPIR-V is still disassembled at each start and is not included in `convert`. How much it costs, not measured.
