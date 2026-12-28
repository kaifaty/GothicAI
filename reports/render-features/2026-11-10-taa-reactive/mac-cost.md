# Price of the reactivity mask on Mac: analysis by measurement (11.11.2026)

 [#1163](https://github.com/kaifaty/GothicAI/issues/1163) debt, 1 in step ([`step-1v.md`](step-1v.md), Price "section"). Analysis (first two moves) - measurements and temporary tests.  1 cause correction made by third move 11.11.2026 and accepted by appearance and price ["Amendment made"](#amendment-made).

**Main conclusion.** Almost the entire price in the aisle of translucent - from cleaning the mask.  `taa.reactive` attachment with cleanup and save forces GPU Apple tiles to pass all screen tiles. Without a mask, the passage only touches tiles with a translucent. It is enough to remove the cleaning or preservation, and this price is lost. The second part is the mask code in the TAA resolution, its cause of the test was not separated.

## Measurement method

**Test setup.** M1 Pro, Metal, `scripts/perf.sh harbour-night market` (1728×1117 window, four views of 8 from the stage), `JIVAT_GPU_PASSES=1`.  `RelWithDebInfo` builds with FrameProfile as in `perf.sh`:
- **A** — `a545f43a4`, `main` mask;
- **M** — `2f95a0c42`, current `main`;
- **C**  **C2** — `M` with temporary [`probes/cycle-c.patch`](probes/cycle-c.patch) samples and [`probes/cycle-c2.patch`](probes/cycle-c2.patch).

**Tags in results files.** The run is called `<метка>.<номер>-a<попытка>`, the tag is the build: `A`, `M`, `C`, a the C2 build in the series is marked with `D` (the folder of its binary — `C2`). Analysis of the s4 series from the raw data archive:
- `analyze.py <runs>/s4 --ref A` — A series versus M (and C averages D);
- `analyze_cycle.py <runs>/s4 --mode C --table c` — sample C;
- `analyze_cycle.py <runs>/s4 --mode D --table c2` — sample C2;
- `clear_pass.py <runs>/s4 D` — purification time C2.

**What counts.**
- **Frame** — `gpu_ns` frame-buffer (`frameprofile.csv`).
- **Stages of passage** —  `.gpu.csv`: `vs` and `fs`, length of vertices and encoder fragments.
- **`span`** — from the beginning to the end of fragments. It's not the work of the passage: the tops of the encoder start early and wait for previous passes. Example: in the form of the `span` market of the Translucent — 4,3 ms, and its fragments - 0,02 ms. Therefore, the intervals `Translucent` and `TAA` in the previous tables added up the expectation of each other.  `TAA.span` growth at 0,4 ms is basically a shift in the end of Translucent: `TAA.fs` rises at 0,17 ms.

**Cycle test.**
- Assembling with a breakdown changes mode every 250 ms over `steady_clock`: eight phases in a circle, `JIVAT_PROBE_CYCLE=250`, function `Renderer::updateTaaProbe`.
- The phase of the frame analysis takes at the beginning of its line in `frameprofile.csv` (the same clock).
- A frame is considered if it started no earlier than through 60 ms after the phase change and ended in the same phase. 60 ms is the 3–4 of the frame, by this time GPU has completed the frames of the previous phase.
- The difference between the two phases is taken inside each species: the same camera, the same background load. Then it is averaged by the types of all runs. ± - Standard error by type.
- Same "phase twice" (`N − N` in C2) pair is zero check frame −0,12 ± 0,10 and −0,005 ± 0,04 ms, stages within ±0,012 ms.
- Analysis — [`probes/analyze_cycle.py`](probes/analyze_cycle.py).

**The rule of quiet GPU.** The previous rule (loading GPU before and after running below 30 %) was replaced by selecting species from someone else’s load during the species itself.
- **Why is it replaced.** The first series of this move were as usual, but inside the "clean" runs were views with a frame 50–80 ms instead of the clean runs 18.  GPU was loaded with iOS, Blender, `ibtool` and `xcodebuild` simulators from other sessions.
- **How species are selected.** `gpumon.py` reads `ioreg` ’s accumulated GPU time every second of every process (AGX user clients, `AppUsage.accumulatedGPUTime`). A species is considered if processes other than the game, `WindowServer`, and Claude applications have taken up less than 5 % GPU over the lifetime of the species. `WindowServer`  Claude is 7–11 %: this background is constant, it is recorded but not limited to.
- **Records of the first 12 runs.** In them, the process names are shifted to one client: `ioreg` prints `AppUsage` before `IOUserClientCreator`, and the first version of the analysis did not take this into account, the amount is correct. For these runs, the game is considered the largest consumer, and the rest, along with the background, should be less 15 %. Checking only on 16 runs with corrected parsing gave the same conclusions  `N − Z` +0,70 ± 0,08 and +0,83 ± 0,07 ms other differences in frame within ±0,13 ms from the tables below, in stages within ±0,01 ms.
- **Other rules for running.** One game at a time: the series waits until no `Gothic2Notr`; the game that was played by someone else is not considered. Species selection in [`probes/analyze.py`](probes/analyze.py), runs - [`probes/series3.sh`](probes/series3.sh) and [`probes/start-s4.sh`](probes/start-s4.sh).

**Series s4** (11.11, 00:14–01:23): 28 the 7 runs of each build (A, M, C, C2) all ended without someone else playing next to each build.  17 species discarded from 224 over someone else's load:
- C2.1: 7 species (16–56 %);
- C.1: 4 harbor-view (39–51 %);
- A.2: 3 market-market (16–23 %);
- C.3: 2 market-market (15–22 %);
- C.7: 1 harbor-view (5,5 %).

Pilot series of the same course (before the cycle and before the selection by species) are not included in the conclusions.

##  1 Question: Is the Price Really Real

**Yes. On the frame, it is larger than expected by intervals: about 0,6–0,8 ms, not 0,44–0,71.**

**Serie A vs M** (different builds, different runs). The average of four species, in each form - the average for clean runs; ± — standard error run-through. Clean views of the regime: Harbour A 7/7/7/7, M 7/7/7/7; market 6/6/6/7, M 7/7/7/7. File — [`probes/result-series-A-M.txt`](probes/result-series-A-M.txt).

| ms | harbor A | harbor M | M − A | market | market M | M − A |
|---|---|---|---|---|---|---|
| frame `gpu_ns` | 17,48 | 18,40 | **+0,92 ± 0,19** | 21,23 | 22,52 | **+1,29 ± 0,33** |
| Translucent `fs` | 0,095 | 0,321 | **+0,226 ± 0,004** | 0,022 | 0,271 | **+0,249 ± 0,001** |
| Translucent `vs` | 0,164 | 0,168 | +0,004 ± 0,002 | 0,200 | 0,205 | +0,005 ± 0,002 |
| TAA `fs` | 1,816 | 1,985 | **+0,169 ± 0,013** | 1,807 | 1,974 | **+0,168 ± 0,014** |
| TAA `vs` | 0,152 | 0,156 | +0,004 ± 0,002 | 0,186 | 0,190 | +0,004 ± 0,002 |
| Translucent `span` | 3,40 | 3,65 | +0,25 ± 0,03 | 4,33 | 4,63 | +0,30 ± 0,03 |
| TAA `span` | 5,20 | 5,61 | +0,41 ± 0,04 | 6,13 | 6,58 | +0,45 ± 0,04 |

- In `M`, in addition to the mask, 14 PR is also added after `a545f43a4`, including GI 2b-2 and 2b-3 steps and lamps.  `M − A` is not a single mask.
-  Translucent and TAA were not affected by these PR stages. Their height coincides with a pair of "mask as in `main` vs. the mask taken out" inside a single run.

**Inside the run, N vs Z** (just a mask, same assembly). `N` —  `main`, `Z` - everything is taken out: no attachment, no resolution from `a545f43a4`, push particles.

| ms | harbor, C | harbor, C2 | market, C | market, C2 |
|---|---|---|---|---|
| frame | +0,61 ± 0,05 | +0,79 ± 0,08 | +0,69 ± 0,08 | +0,80 ± 0,05 |
| Translucent `fs` | +0,219 ± 0,010 | +0,217 ± 0,008 | +0,253 ± 0,004 | +0,242 ± 0,004 |
| TAA `fs` | +0,142 ± 0,013 | +0,139 ± 0,009 | +0,156 ± 0,009 | +0,126 ± 0,006 |
| species | 23 | 25 | 26 | 24 |

**Answer.** The growth of the stages is real: fragments Translucent +0,22…0,25 ms  TAA +0,13…0,16 ms fragments, no vertices change.
- The frame rises in price on 0,61…0,80 ms: more than the sum of two stages (0,36–0,40), more details - below.
-  C and C2 builds diverge on frame at 0,1–0,2 ms. It's the scatter between assemblies and runs; they match in stages.

##  2 Question: What it is made of

**First assembly with cycle samples (C).**  `O` phase difference (mask switched off as `taaReactive=0`) within view, MS, harbor/market. File — [`probes/result-cycle-c.txt`](probes/result-cycle-c.txt).

| Sample (which is changed against O) | Translucent `fs` | TAA `fs` | frame |
|---|---|---|---|
| no second attachment: only `sceneLinear` pass and depth, same shaders | −0,223 ± 0,008 / −0,247 ± 0,003 | −0,005 / +0,004 | −0,37 ± 0,06 / −0,40 ± 0,09 |
| the attachment is cleaned, but not preserved (`Clear`, `Discard`) | −0,220 ± 0,009 / −0,246 ± 0,003 | −0,004 / −0,000 | −0,40 ± 0,06 / −0,45 ± 0,08 |
| the attachment is retained but not cleaned (`Discard`, `Preserve`) | −0,218 ± 0,009 / −0,246 ± 0,004 | +0,005 / +0,014 | −0,43 ± 0,06 / −0,48 ± 0,08 |
| stainless-binding and mask code (shader `a545f43a4`) | +0,006 / −0,004 | **−0,107 ± 0,009 / −0,098 ± 0,008** | −0,16 ± 0,05 / −0,13 ± 0,10 |
|  `setPushData` -free for particle baskets | +0,000 / +0,004 | −0,014 / +0,007 | −0,05 ± 0,08 / +0,03 ± 0,12 |
| hollow (`Z`) | −0,222 / −0,248 | −0,096 / −0,097 | −0,58 ± 0,07 / −0,51 ± 0,12 |
| the mask is on (`N`, as if it were a mask `main`) | −0,003 / +0,006 | +0,046 ± 0,009 / +0,060 ± 0,010 | +0,03 ± 0,08 / +0,17 ± 0,09 |

**Second assembly (C2): editing sample and zero pair.** MS, harbor/market, file — [`probes/result-cycle-c2.txt`](probes/result-cycle-c2.txt).

| Pair | Translucent `fs` | TAA `fs` | frame |
|---|---|---|---|
| `N − N`, zero-point | −0,002 / −0,003 | +0,012 / −0,003 | −0,12 ± 0,10 / −0,005 ± 0,04 |
| `N − Z`, mask | +0,217 / +0,242 | +0,139 / +0,126 | +0,79 ± 0,08 / +0,80 ± 0,05 |
| `O`, no investment − `O` | −0,225 / −0,245 | +0,033 / +0,016 | −0,50 ± 0,06 / −0,42 ± 0,05 |
| `O`, faceless − `O` | −0,002 / −0,004 | −0,088 / −0,092 | −0,14 ± 0,06 / −0,12 ± 0,06 |
| `N − O`, mask-reading | −0,010 / −0,003 | +0,056 / +0,047 | +0,10 ± 0,07 / +0,19 ± 0,07 |
| **`N` + mask is cleaned by its passageway − `N`** | **−0,214 ± 0,009 / −0,241 ± 0,004** | +0,020 / +0,024 | **−0,34 ± 0,08 / −0,41 ± 0,05** |
| `N` + mask is cleaned by its passageway − `Z` | +0,003 / +0,001 | +0,159 / +0,150 | +0,45 ± 0,14 / +0,39 ± 0,05 |
| `O` + mask is cleaned by its passageway − `O` | −0,222 / −0,244 | +0,020 / +0,014 | −0,39 ± 0,08 / −0,38 ± 0,05 |

**The sum of the parts converges with the whole.** C2, frame: attachment (0,50 / 0,42) + code in resolution (0,14 / 0,12) + reading with the mask on (0,10 / 0,19) = 0,74 / 0,73 ms at `N − Z` 0,79 / 0,80. The remaining frame passes (GBuffer, lighting, water, reflections and fog, tonmapping, bloom) in `N − Z` do not change: the difference in their fragments within ±0,02 ms.

### Reason 1: Cleaning and saving the mask - passing the translucent bypasses the entire screen (found)

**Evidence.**
- Without a mask, the passage fragments cost as much as on the translucent screen: in the harbor with braziers 0,09–0,10 ms, on the 0,02 ms.
- With the attachment of `Clear`/`Store` — 0,31 and 0,27 ms. The premium is almost the same in both scenes (+0,22 and +0,25), although the amount of translucent in them varies. So it's coming from the screen area, not from particle fragments.
- Previous `setColorWriteMask(1, 0)` test showed this too: recording fragments is not to blame.
- Removing one thing – cleaning (`Discard`, `Store`) or saving (`Clear`, `Discard`) – is as cheap as removing an attachment altogether: three samples diverge less than 0,005 ms.
- The duration of the fragments of the empty cleaning passage is not evidence, so the calculation "per tile" from the first version of the note is removed.  [`probes/clear_pass.py`](probes/clear_pass.py) script finds this encoder: on Metal, the encoder without renderings has no label, it is an encoder without renderings before the encoder Translucent. His median in two series:
  -  C2 — 0,263 ms in the harbor and 0,255 ms on the market ([`probes/result-clear-pass-c2.txt`](probes/result-clear-pass-c2.txt));
  - assembly with editing - 0,027 and 0,021 ms ([`probes/result-clear-pass-fix.txt`](probes/result-clear-pass-fix.txt)).
  
  The encoder is the same, and the duration is different. The interval of fragments of an empty encoder depends on what work it overlaps with, and its price does not show. The price of cleaning passes is given only by the (frame "see Adjustment made"). `span` this encoder also does not mean anything: the encoder without drawings marks the beginning of the vertices is put long before its operation.

**An explanation that fits all the samples.**
- Tail GPU Apple in the aisle, where all the attachments `Load`/`Store`, can not touch the tiles without primitives: in memory already lies the result.
-  `Clear` + `Store` attachment requires you to write down a cleared value in each tile. The pass becomes full-screen: each tile starts, loads `sceneLinear` and depth, and saves all three attachments.
- If the refined value is not retained or the attachment is not cleared, the empty tile can be skipped again.
- Why the frame is more expensive than the Translucent (0,42–0,50 vs. 0,22–0,25 ms), the samples were not separated. Possible reason is loading and retaining color and depth in all tiles that interfere with the operation of adjacent aisles.

### Cause of 2: mask code in TAA (resolution not found, only narrowed)

- The mask code costs the 0,09–0,11 ms resol fragments and the 0,12–0,16 ms frame, even when the mask is off. The mask is selected by the push constant, there is no `texelFetch(reactive)` sample.
- Reading the mask when the mask is turned on adds more 0,05–0,06 ms fragments and 0,10–0,19 ms frame.

**Discarded:**
- bytes: R8 in the full screen - 2 MB, and with the mask off, there is no sampling, and the price is;
-  `push.reactive` branch: it is the same for all pixels.

**There's no metering of guesses:**
- registers and shader employment: the mask code is in the variant and when turned off;
- superbinding texture and sampler (binding 4).

Check them can Shader Profiler in the capture of the frame Xcode (employment and registers `taa_resolve_h` with a mask and) without or a couple of "samples binding without" code "and code without binding". They're not in this course.

### Push-particle-like

`cmd.setPushData` for each basket of particles, nothing is noticeable: a frame of −0,05 ± 0,08 and +0,03 ± 0,12 ms, stages within ±0,014 ms. After `setPipeline` Tempest to Metal and so transfers push data again (`pushData.durty`), so that the extra call changes only the copy to the copy CPU.

### What does he see Metal

- **Downloading and saving activities** — backend (`mtcommandbuffer.cpp`, `mkLoadOp`/`mkStoreOp`).  Translucent: `sceneLinear` — `Load`/`Store`, depth - `Load`/`Store`, mask — `Clear`/`Store`.  TAA Resolution: History — `DontCare`/`Store`.
- **Breaking the passageway.** The `SplitSceneCount` (`ioreg`, `IOAccelerator` → `PerformanceStatistics`) was held on 0 all runs, including ten counts during the run C2. The passage is not broken due to overflow of the buffer parameters. The meter is common to all GPU, so zero "for all time is" stronger than checking one pass.
- **The size of the tiles** and the number of tiles processed through `ioreg` and intervals are not visible.  `xctrace` recording with Metal System Trace template was not removed: its encoder intervals are the same as the stages in `.gpu.csv`, and there are no tiles in it.

**What to see in frame capture Xcode**, if you need to confirm the mechanism directly:
- at the Translucent pass with the `Clear`/`Store` mask and `Load`/`Store`: tiles and bytes of loading and saving attachments (section Performance → Counters);
-  `taa_resolve_h` with and without a mask: employment and registers in the Shader Profiler.

##  3 Question: What to Do About It

### Edit for 1 Cause: Cleaning the Mask with Your Pass

**What's changing** ( `ClearPass` -like `cycle-c2.patch`, `Renderer::draw`):
- before the passage of the translucent - an empty passage `cmd.setFramebuffer({{taa.reactive, Tempest::Vec4(), Tempest::Preserve}})` without drawings;
- the passage itself takes the mask as `{taa.reactive, Tempest::Preserve, Tempest::Preserve}`.

It's about five lines in `renderer.cpp`, shaders don't change.

**How much does it pay back** (C2, species):
-  −0,34 ± 0,08 ms in the harbor and −0,41 ± 0,05 ms in the market;
-  Translucent fragments return to the level without a mask (+0,003 and +0,001 ms `Z`);
- your cleaning pass is independent of previous passes and can go next to them. Against the passage without attachment frame more expensive on 0,11 ms in the harbor and on 0,04 ms in the market.

**What's left after the edit** (C2, vs `Z`, Harbour/Market):

| Merca | Translucent | TAA | together | target +0,2 ms |
|---|---|---|---|---|
| `span` — debt-measure #1163 and `step-1v.md` | +0,032 ± 0,024 / +0,022 ± 0,012 | +0,180 ± 0,026 / +0,150 ± 0,011 | **+0,21 / +0,17** | at the harbour border, to the market target |
| `fs` — fragmentation | +0,003 / +0,001 | +0,159 / +0,150 | **+0,16 / +0,15** | purposely |
| frame | | | **+0,45 ± 0,14 / +0,39 ± 0,05** | no-film-shot; the frame remains more expensive than the assembly without a mask on 0,4 ms |

- The measure of debt — `span`; the price is adjusted from +0,57 / +0,52 ms (`N − Z`) to +0,21 / +0,17. `fs` it is shown side by side as the work of the passages themselves, it does not replace the measure.
- Residue on the frame - resolution: mask code (0,12–0,14 ms frame) and its reading (0,10–0,19), - and the clearing pass itself (0,04–0,11).

**What is the threat of the view: nothing, according to the plan.**
- The mask before the translucent is also equal to zero: it is only cleaned earlier.
- No one writes it between cleaning and passing.
- Mixing and resolving the same.
-  GI debugging passes after translucent put their pass with one attachment and are not affected.

**How to take it:**
1. **Type.**  1 and 3 clips with mask and `metrics.py`, as in The "Circle of Savings" `step-1v.md`. The number of light sparks (peak, sum) and flickering after smoke should coincide with the current to thousandths of the light.
2. **Cost.** Series of this method: Assembly with a cycle, where editing and `main` alternate inside the run, plus a pair against `Z`. Translucent + TAA  `Z` is given by `span` (debt measure) and `fs`, frame is next to.

**I haven't tried.** Cleaning inside the already full-screen passage, for example, the second attachment at the lighting passage. It would also save a separate encoder (0,04–0,11 ms frame), but changes the lighting pipelines and requires you to check on Metal that the unwritten output retains the cleared value.

### For the reason 2

No correction: cause not separated. The next step is Shader Profiler in Xcode or the "no-code binding" and "no-tether code" samples, then the solution: individual options for a resolute or other mask reading.

## Amendment made

**What's in the code.** Committ `95036ab47`, `Renderer::draw` (`common/graphics/renderer.cpp`):
- before passing the semi-transparent empty passage `{taa.reactive, Vec4(), Preserve}` clears the mask, debugging tag `Reactive-clear`;
- the passage itself takes the mask as `{taa.reactive, Preserve, Preserve}`;
- A comment in the code explains why: Cleaning the aisle itself caused GPU Apple to bypass all screen tiles.

Shaders, formulas, omissions, weight of materials, ceiling and `Lref` did not change. The path is one for all backends why - (in the Price on "the backend Ryzen").

### Acceptance

| What | Where and how | Outcome |
|---|---|---|
| View, stop frames, Metal | Mac, 1280×720, deterministic copy of `taa-reactive-stills` ([`probes/taa-reactive-stills-det.bench`](probes/taa-reactive-stills-det.bench)), mask 1, `JIVAT_VSM=0`; `main` double-run; frame | **all 12 frames match bytes to bytes** in all pairs: `main`–`main`, edit-edit, `main`-edit; frame |
| View, stop frames, Vulkan | Ryzen, 1920×1080, same scenario and the same variables | **mask type: 12 from 12 bytes to bytes** four-way.  11 from 12 frames give 0 differences in at least one pair of `main`-edit. `waterfall-270` does not coincide in any pair (5–17 pixels, 1 level), but two runs of the same build also diverge: `main`–`main` 5 pixels, editing and editing 17 |
| View, clips 1 and 3 | Ryzen, 1920×1080, `taa-reactive-clips`, `metrics.py`;  1 mask for `main` and editing two runs ([`probes/result-clips.txt`](probes/result-clips.txt)) | peak of 0,799 sparks in all four; sum 0,665; glimmer 1,134–1,135; water 1,248; rest 0,185–0,186. The difference between two `main` runs (up to 0,0009) is the same as between `main` and editing |
| Synchronization, Vulkan | Ryzen, Khronos validation with synchronization check ([`probes/vk-validation.patch`](probes/vk-validation.patch)), `taa-reactive-stills` with 1, `main` and editing | both have the same types of messages: WAW depth when sent (469 and 469), RAW in `vkCmdDispatch` (367 and 209), one layout error when sending. **There are no color attachments, cleaning passage and semitransparent messages** |
| Cost, Mac | see below | `span` Translucent + TAA maskless: **+0,18 / +0,17 ms +0,2**; frame is cheaper than `main` on 0,21 / 0,29 ms |
| Cost, Ryzen | see below | cleaning pass – 0,007–0,010 ms, Translucent and TAA are cheaper at 0,005–0,006 ms;  +0,026 / +0,023 / +0,002 ms frame within the scatter ±0,03 |
| `gothic-taa-test`, build-up Mac | check-up `engine-targets.sh . gothic-taa-test` | pass |

**Stop frames before deterministic copy.**
- The `taa-reactive-stills` scenario as is on Ryzen with `JIVAT_VSM=0` does not repeat two-run `main` diverge 12–1 105 pixels (1–7 levels)  10 frame 12. So the byte comparison on it proves nothing.
- Copy with `deterministic on` and `streaming wait` before each frame `streaming-shots`. On Mac it repeats itself completely Ryzen there's a trail of the test bench in 1–3 (level #946).
- The copy is in `probes/` and is not included in `scripts/bench/`.

### Price for Mac

Build with [`probes/cycle-fix.patch`](probes/cycle-fix.patch) cycle over editing, 8 runs ( `fix` series, label `F`). Alien load in any form did not exceed 5 %: 32 views on the scene, no discarded. Phase:
- `F` — editing;
- `N` — purification `main`;
- "without" attachment – mask is off, no attachment;
- `Z` — hollow.

Each phase goes twice in a circle. Zero frame pairs: `F − F` −0,03 ± 0,05 and +0,03 ± 0,05 ms `N − N` −0,12 ± 0,06 and −0,07 ± 0,04 ms; in stages - within ±0,03 ms. Analysis - `analyze_cycle.py <runs>/fix --mode F --table fix`, conclusion — [`probes/result-cycle-fix.txt`](probes/result-cycle-fix.txt).

| MS, harbour/market | Translucent `span` | TAA `span` | together `span` | Translucent `fs` | TAA `fs` | frame |
|---|---|---|---|---|---|---|
| `F − N`, rule-up `main` | −0,188 / −0,222 | −0,196 / −0,237 | −0,38 / −0,46 | −0,215 / −0,250 | −0,004 / −0,011 | **−0,21 ± 0,04 / −0,29 ± 0,04** |
| `F − Z`, mounting | +0,018 / +0,026 | +0,163 / +0,140 | **+0,18 / +0,17** | +0,003 / +0,001 | +0,160 / +0,137 | **+0,34 ± 0,02 / +0,31 ± 0,02** |
| `N − Z`, `main` maskless | +0,206 / +0,248 | +0,360 / +0,376 | +0,57 / +0,62 | +0,218 / +0,251 | +0,164 / +0,148 | +0,55 ± 0,03 / +0,60 ± 0,04 |
| `F` mask off without attachment | +0,013 / +0,024 | +0,054 / +0,050 | +0,07 / +0,07 | +0,003 / +0,000 | +0,056 / +0,049 | +0,17 ± 0,03 / +0,12 ± 0,03 |

- **The measure of debt (`span` Translucent + TAA).** It was +0,57 / +0,62 ms., became **+0,18 / +0,17 ms +0,2**.
- **Fragments.** Translucent back up the level without a mask; residue - TAA, +0,16 / +0,14 ms (resolution cause 2).
- **Frame.** The edit returns 0,21 / 0,29 ms, but the frame is **it is more expensive to build without a mask on 0,34 / 0,31 ms**: this is a resolution with the mask code and its reading. The target on the frame in debt was not put.
- **Your cleaning pass.** Against a mask turned off without attachment, the frame is more expensive on 0,17 / 0,12 ms. This difference includes reading the mask with a resolution (TAA `fs` +0,05; in C2 reading cost the frame 0,10–0,19 ms), so the cleaning passage itself is not separately allocated. 0,17 / 0,12 ms is its upper limit.

### Price for Ryzen

RTX 3080, Vulkan, 1920×1080, `scripts/perf.sh harbour-night market forest` with `JIVAT_GPU_PASSES=1`. Four `main` runs and interspersed edits (A B A B, twice). Average GPU frame, ms; ± — standard error run-off. Conclusion - [`probes/result-ryzen-perf.txt`](probes/result-ryzen-perf.txt), script — [`probes/ryzen_cmp.py`](probes/ryzen_cmp.py).

| | harbor | market | forest |
|---|---|---|---|
|  `main` frame/editing | 2,411 / 2,438 | 2,567 / 2,590 | 2,428 / 2,430 |
| frame-match | +0,026 ± 0,037 | +0,023 ± 0,027 | +0,002 ± 0,032 |
| passageway `Reactive-clear` | 0,008 | 0,009 | 0,007 |
| Translucent | −0,002 | −0,002 | −0,002 |
| TAA | −0,003 | −0,003 | −0,004 |

**Decision on the rule of motion** (pass more expensive than +0,02 ms frame - leave it only for the purpose of Metal). On the lines of the passages, the cleaning pass costs 0,007–0,010 ms, and together with the cheaper Translucent and TAA — +0,002…+0,004 ms. The frame difference (+0,002…+0,026 ms) is less than their standard error (0,03–0,04): this number of runs can not distinguish the value of about 0,02 ms from zero. More 0,02 ms pass only on the middle harbor and market, and then within the noise. So the path is left to all backends: so Vulkan checks the same code that goes to the backend Metal. If these averages are considered to be exceeding, the rule is executed by one `#if defined(__APPLE__)` around the cleaning passage.

## What's not verified

- **Tail explanation of cause 1** removed from the samples (cleaning, preservation, empty passageway). Counters tiles in the capture of Xcode it is not confirmed, the size of the tiles is not measured.
- **The reason for the price of the mask code in the resolution** (registers, employment, references) not found.
- **Why the frame is more expensive from the attachment than the passage fragments** (0,42–0,50 v. 0,22–0,25 ms), not disassembled.
- **Other resolution and other scenes.** Measurement only for 1728×1117 (`vidResIndex=0`) window and `harbour-night` scenes `market`. The price coming from the screen area should rise with resolution.
- **Species selection in the first 12 runs** it is estimated by the amount, not by the names of the processes. Check on 16 runs with corrected parsing coincided.
- **Recording `xctrace`** he did not (see "what he saw Metal").
- **Price of editing on Ryzen by frame** not separated from noise: ±0,03 ms with four runs to the side, see "Price on Ryzen".
- ** Vulkan frames in deterministic copy** they are not completely repeated (the 1–3 level test bench trail in terms of frames), so on Ryzen byte verification relies on the type of mask (12 from 12) and on pairs with zero. Full byte check of the frame - on Mac.
- **Clips** stripped Ryzen (Vulkan);  Metal view accepted by stop frames.

## Files

- [`probes/cycle-c.patch`](probes/cycle-c.patch)  [`probes/cycle-c2.patch`](probes/cycle-c2.patch) - Temporary Samples to `2f95a0c42`. It's phases `Renderer::updateTaaProbe`variant `taa_resolve_h_nomask` flags `drawTaa` and `PfxBucket::drawCommon`. They don't go into the branch.
- [`probes/series3.sh`](probes/series3.sh), [`probes/start-s4.sh`](probes/start-s4.sh), [`probes/gpumon.py`](probes/gpumon.py), [`probes/gputime.py`](probes/gputime.py), [`probes/gpuload.sh`](probes/gpuload.sh) — run-off of the series and account for someone else's load. Paths - the time folder of this move.
- [`probes/analyze.py`](probes/analyze.py), [`probes/analyze_cycle.py`](probes/analyze_cycle.py), [`probes/clear_pass.py`](probes/clear_pass.py) — analysis. Their output: `result-series-A-M.txt`, `result-cycle-c.txt`, `result-cycle-c2.txt`, `result-clear-pass-c2.txt` in series s4; `result-cycle-fix.txt`, `result-clear-pass-fix.txt` series `fix`.
- Acceptance of editing:
  - [`probes/cycle-fix.patch`](probes/cycle-fix.patch) — sample over-the-line; [`probes/start-fix.sh`](probes/start-fix.sh) — series `fix`;
  - [`probes/vk-validation.patch`](probes/vk-validation.patch) — Khronos validation with a synchronization check on the Ryzen (`JIVAT_PROBE_VK_VALIDATION=1`, layer manifest - `~/gothic-ai/taa-reactive/vk-layer` on the Ryzen);
  - [`probes/taa-reactive-stills-det.bench`](probes/taa-reactive-stills-det.bench) — deterministic;
  - [`probes/ryzen_cmp.py`](probes/ryzen_cmp.py) and `result-ryzen-perf.txt` - price Ryzen; `result-clips.txt` — `metrics.py` clip-wise.
- Raw data from s4 and `fix` (`frameprofile.csv`, `.gpu.csv`, `gpumon.jsonl`, `status.json` for each run) – `/Volumes/DevSSD/Dev/tmp/taa-mac-cost/runs-s4.tar.xz` archive on Mac, outside git ( `fix` series – in it, folder `fix/`).
