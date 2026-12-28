# Why the lamp facets cache didn't give a win (4.11.2026)

Study to [step 2b](step-2b.md). The progress of the performer is interrupted by the limit: runs on Ryzen did not wait for the `gq` queue, where navigation training was carried out. Below is what is measured and what is not.  `.bench/…` folders saved to storage: `/mnt/shared/gothic-ai/vsm-cache/bench-2026-11-04/`, no builds.

## Answer

On paper, the cache should have speeded up the frame. It didn't accelerate for three reasons:

1. **There was almost nothing to save.** "≈5 + 5 MS" page passes from step 2a - subtraction artifact `JIVAT_GPU_SKIP`. Without pages of shadows, PCSS lamps come out earlier, and its cheaper was recorded on the account of pages. At intervals encoders, page passages are ≈1,7 ms on Mac and without cache. The winning ceiling is around 1 ms GPU.
2. **There was a price error in the code.** The collection of changes wrote spheres from animation streams under one common mutex: ≈4 800 calls per frame, ≈3 μs each, total 14–17 ms over streams. The main stream still bypassed ≈17–18 thousand spheres per frame - ≈0,6 ms. Ryzen it rests on the processor, so these ≈1,6 ms fell into the frame as a whole, and the win on GPU is not visible at all. Mutex in branch removed (`25a0028b`), on Ryzen repair is not measured.
3. **Almost all the faces are going back anyway.** The hero stands by the candle, trees in the wind are visible in the openings, and each face of the lamps in the interior is collected on top of a copy of statics: from the cache entirely 0–7 % of pages. Without people, 50–65 %, without people and wind — 90–100 %. The same order in UE5: mobile is drawn on top of the cache each frame. But the statics are heavy (Nanite, millions of triangles), and the Gothic is cheap, and there is nothing to save on it.

Conclusion: the cache in the branch remains. Even with repair, his best win is ≈1 ms GPU on Mac, and only where no one walks by the lamps.  Ryzen is zero while the frame rests on the processor. Price of lamp shadows - PCSS: ≈7,6 ms in the interior on the Mac.

## What's measured

### 1. What the Ryzen frame rests on - not filmed

From the finished runs (`.bench/perf-20261104T092926Z-99797` - 0, `.bench/perf-20261104T093629Z-42239` - 1 cache) can be seen:
- frame time is equal to the time of the processor on the frame - 12,28 and 13,90 ms in the interior;
- GPU- Vulkan `perf.sh` does not have time for the.

 1280×720 runs and `nvidia-smi` recordings were in line and were not filmed.

### 2. Where to find +1,6 ms on Ryzen: CPU

Processor zones, Ryzen interior, 0 cache → 1 cache, ms per frame:

| Zone | Cash 0 | Cash 1 | Difference |
|---|---:|---:|---:|
| `encode_main` | 2,65 | 3,47 | +0,82 |
| `parallel_animation` (wall) | 5,14 | 5,90 | +0,76 |
| `finish_step` | 5,16 | 5,92 | +0,76 |
| `npc_anim_*` (flow-rate) | 12,23 | 18,60 | ≈+6,4 |
| `world_logic`, `prepare`, `physics` | — | — | ±0,02 |

All the frame addition is 0,82 + 0,76 ≈ 1,6 ms of processor time.

Added zones profiler — `vsm_changes`, `vsm_instance_elapsed_sum`, `vsm_encode` — and counters of the spheres. They showed up on Mac (`.bench/perf-20261104T101126Z-95342`, cache 1):
- **`updateInstance`.**  VSM is called ≈4 800 once per frame. In total, the animation streams it costs **13,7–16,8 ms** — ≈3 μs per call. This is the expectation of a total mutex: ≈6 200–6 800 shifted spheres per frame from workflows. To this was added the calculation of the sphere for each call.
- **`commitVsmChanges`** (`vsm_changes`) — 0,48–0,64 ms main stream per frame. This is bypassing all animated and all objects in the wind and unloading ≈17–18 thousand spheres.
- **Recording of teams VSM** (`vsm_encode`) — 0,20–0,23 ms vs 0,14 ms without cache, i.e. +0,07–0,09 ms.

**Fixing** ( `25a0028b`)commite: the sphere is written through the atomic index in a double buffer, without mutex; in `updateInstance`, it is built only when it is changed; in the wind, the sphere is cached. After that, Mac `vsm_instance_elapsed_sum` — **1,46–1,72 ms** instead of 13,7–16,8, `vsm_changes` former 0,59–0,63 ms (`.bench/perf-20261104T104452Z-32699`). The interior picture is the same: the difference with the cache 0 — 0,002. On Ryzen, repair is not measured.

### 2?. Branch with 0 cache vs. `main` - not removed

A temporary copy of the `d72dc954` database is in `.bench/base-src`;  `perf.sh` is sent to a separate folder Ryzen `perf-stand-base`. The run didn't wait for the queue.

### 2in. GPU — Mac

By intervals of encoders, interior ([step 2](step-2b.md#price-for-mac)):
-  VSM — 1,72 ms without cache and 1,79 ms with cache;
- cache solutions passes - ≈0,03 ms, `vsm_cache_store` — 0,005 ms;
- second draw pass - 0,73 ms, of which ≈0,45 is the constant price of passage on the 128 MiB.

 Ryzen not filmed.

### 3. Why the interior on Mac goes to zero

 `JIVAT_VSM_CACHE_IGNORE` (switch measuring only; the shadows of the) unbelievers are removed from the face of the. Test setup `perf-interior`, Mac 1920×1080; pages of lamps "from cache whole" by type:

| Removed from discharge | From the cache entirely |
|---|---:|
| nothing | 0–7 % |
| objects (`Movable`) | 0–7 % |
| wind | 0–22 % |
| animated (, NPC) | ≈50–65 % |
| animations | ≈55–75 % |
| animated and windy | ≈90–100 % |
| everything | 100 % |

All facets of the interior are kept in the "assembly on top of the copy" of the hero (the sphere `Animated` ≈2,3 m in 0,9 m from the candle) and trees in the wind, which the candle sees through the openings. Magazines — `.bench/ign-int-*/game.log`.

## Not done

- Ryzen:
  - frame-point (1280×720, `nvidia-smi`);
  - pairs of 0 / 1 / 1 cache without collection and with repair, two runs mixed;
  - base cache 0.

  Chain scripts — `.bench/ry.sh`, `.bench/ry2.sh`.
- Mac: repetitive runs with repair and encoder intervals " 0 cache vs 1 cache without collection" – the margin of winning on paper (`.bench/mac2.sh`, `.bench/mac3.sh`).
-  4 point in full: ways to remove the remaining 0,6 ms `vsm_changes` (screening out spheres away from lamps, wind further than N m - static, a copy of the edge only when the pages are touched) and evaluating each in MS.

## Preliminary conclusion

On Ryzen, the frame rests on the processor. Cache cost ≈1,6 ms of the processor: a general mutex of collecting changes in animation streams and bypassing objects in the main stream. The win on GPU is not visible at all.

Mutex repair removes the bulk of the flow price: on Mac, the flow amount fell by ~9 times. Remain ≈0,6 ms of main stream for collecting spheres and ≈0,1 ms of command recordings.

On Mac, the frame rests on the GPU. Page passes and no cache cost ≈1,7 ms, so the best cache win is on the order of 1 ms per frame, and only if people and wind do not keep the edge in the assembly.

Repair the cache is only together with the screening of spheres on the processor. Otherwise, on Ryzen it remains in the red, and on Mac it is near zero.

## Checking the moderator

- **Ryzen.** Zones are checked by run folders. Interior: `parallel_animation` 5,14 → 5,90 ms `encode_main` 2,65 → 3,47 ms. Market: 5,15 → 5,92 and 2,66 → 3,50 ms.
- **Mac, mutexing.** `vsm_instance_elapsed_sum` interior 16,1 → 1,66 ms. But the `parallel_animation` wall on Mac hasn't changed from repair 7,4 and 10,1 ms before it, 7,6 after, 6,6–7,1 with cache 0. On Mac, animation streams are not a bottleneck. Whether repairing +0,76 ms `parallel_animation` will remove Ryzen is unknown before running there.
- **Mac, frame-time.** All branch runs, 2560×1440, `-vsm 1`, interior  0 — 59,2…65,7 ms (6 runs)  1 — 57,3…77,9 ms (7 runs). In the harbor and on the market spread 5–15 ms. The difference in 1 ms frame time on Mac will not show, only the intervals of encoders.
- ** Ryzen replay not expected.** When tested, `gq` queues kept navigation training and other applications for ≈9 h. The conclusion from this run does not depend: even with a zero price on the processor, the cache on Ryzen does not give a win.

**If we go back to the branch:**
- measure `25a0028b` on Ryzen with 0 / 1 cache pairs, two runs each (script - `.bench/ry2.sh` in the archive);
- select spheres only in the radius of the lamps - will remove ≈0,6 ms of the main stream;
- copy the edge with pages that are touched by the sphere of the mobile, and not the whole - will remove part of the ≈0,45 ms passage through the atlas.
