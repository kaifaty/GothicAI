# GPU Apple M1 (G13)  Metal tools: how to measure registers and kernel employment and what to optimize in shaders

Study 2026-11-08, Mac M1 Pro (`metal-arch --default` → `applegpu_g13s (Apple M1 Pro)`), macOS 27.0.1, Metal toolchain 32023.921 (MetalToolchain v27.1), xctrace 27.0. The game was not started, the tracks were not written, the code of the repository did not change. All local samples are compilations of one kernel without dispatch, in scratchpad.

The reliability labels in each line:
- **[dock]** — documentation, WWDC or Tech Talk Apple;
- **[file Apple]** — files that Apple delivers to macOS or Xcode (metric definitions, strings in binary) that I read;
- **[RE]** — reverse engineering of third-party authors (Asahi Linux, Dougall Johnson, Philip Turner);
- **[measurement]** — my local Apple compiler measurement on this Mac, sample code is given in the section 1;
- **[code]** — repository;
- **[conclusion]** — my conclusion, not checked by the measurement of the frame.

Main result. The real number of registers of any kernel can be obtained in seconds, without Xcode and without playing: the private option of the `1<<18` piplin fills in the kernel `MTLComputePipelineReflection.performanceStatistics`.  `ssao.comp` on G13S: **36 temporary 32-bit registers, 59 uniform-registers 0 byte spilt, 515 instructions, 3344 byte threadgroup memory**. The hypothesis "SSAO rests on registers" is incorrect. Before transferring to the registers, the employment ceiling was set by threadgroup memory (about 36 SIMD groups per core), the registers give a ceiling around 46 (inference from RE data about the size of the register file). The whole history of the project measurement fits into the picture of "employment is important to ~30–36 SIMD on the core, above saturation". Next, the gain should be sought in the chain of delays per sample (read → wait → read – change – write shared memory → barriers) and in the expense of iterations of the adaptive cycle, not in registers.

## 1. How to get the real number of registers, employment limiter and price by sections of the code of this kernel on this Mac

### Takeaway
There are three ways. (a) The private option `MTLPipelineOption` bit 18 returns the compiler's statistics dictionary: registers, spilts, instructions YAML-remarks LLVM number of instructions for the basic blocks. This is the same data as the Xcode in Pipeline Statistics. (b) Xcode GPU Frame Capture, Pipeline Statistics: documented path  Xcode 13 shows registers by PSO. (c) M1 counters from Apple definitions to `AGXMetalStatisticsExternalA14X-derived.js`: Compute Occupancy, ALU/IC/texture/cache limiters, Kernel Predicated Out ALU %. Native code cannot be disassembled with Apple tools: there is no instruction printer in `metal-objdump`  AGX. The Xcode 15 price is documented only for M3/A17 Pro (family 9).

### Cited Findings

**What is in the tavern and what works**
- In the toulchain there are `metal-objdump`, `metal-nm`, `metal-readobj`, `metal-lipo`, `metal-source`, `metal-tt`, `metal-nt` (`applegpu-nt`  `air-nt`), `metal-binary-perf`, `metal-arch`; `metal-dis` and `gpuarchiver` is not - [ measured]
- `metal-objdump --version` lists the goals of `agx1`, `agx2`, `agx3`, but `metal-objdump -d` on the G13S binary `no instruction printer for target agx2---macho`. Disassembler cut out of assembly - [ measurement]
- The binary archive of piplins Tempest (`~/.cache/gothic-ai/base/derived/pipelines/metal-01fce0269073bfea.bin`, 5,9 MB) is a thick file of two slices: `air64_v29` (MetalLib with AIR) and `applegpu_g13s` (`Mach-O 64-bit GPU executable`). In the native section of `__reflection`, `__vertex` (73 KB) `__fragment` (247 KB), `__compute` (480 KB), `__descriptor`, `__metallib`. Copy the slice: `metal-lipo -thin applegpu_g13s` — [ meter]
- `metal-source --extract=metal-scripts --flatbuffers=json <архив>` it's got a `.mtlp-json`: 100 compute and 51 render Pipeline with fields `max_total_threads_per_threadgroup: 64`, `threadgroup_size_is_multiple_of_thread_execution_width: false` and others. Describers of all piplins of the game can be obtained without its launch - []
- `metal-tt -arch applegpu_g13s -macos-version-min 27.0 -o out.metallib lib.metallib script.mtlp-json` builds a native G13S binary offline. Inside it causes `applegpu-nt ... -N script.mtlp-json` — [ to be measured]; description of stages in `man metal-tt` and `man metal-nt` of the toulchain — [file Apple](file:///var/run/com.apple.security.cryptexd/mnt/com.apple.MobileAsset.MetalToolchain-v27.1.266.1.0asmHp/Metal.xctoolchain/usr/share/man/man1/metal-nt.1)
- `metal-nt -S` (assembly issue) refuses: `[AGX] Plugin interface not implemented: AIRNTEmitAssembly` — [ measurement]
- The `libapplegpu-nt.dylib` compiler plugin has `// Function stack metrics: GPR spills=… bytes, other stack=… bytes, instructions=…, basic blocks=…, temp regs=…, flag regs=…, uniform regs=…, coeff regs=…` comment lines, a static AGX3 (`AvgGPRDynPressure … 32-bit GPRs per Thread`, `MeanOccupancyRequirement`) and `agx2-set-spill-to-lm-tgt-occupancy-limit` ("Occupancy limit in percent over which the shaders are not even considered for spilling to LM") — [ file Apple] (binary lines). Compiler can spit registers into local (threadgroup) memory, not just stack
- Compiler environment variables: `AGC_ENABLE_STATUS_FILE`, `AGC_STATUS_LOG_DIRECTORY`, `AGC_DUMP_MACHO`, `AGC_TEMP_REGS_IN_BYTES`, `AGC_SHARED_REGS_BYTES_COMPUTE`, `AGX_PER_THREAD_LM_SPILL_BYTES` and the entire 104 name is [ file Apple]. `AGC_ENABLE_STATUS_FILE=1` writes in `$HOME/Library/Logs/AGXCompilerHost/` IR,  fast-math "flags and compilation" key (`maxTotalThreadsPerThreadgroup`, `genCompilerStatistics`, `maxTempRegisters`, etc.). But on this version, the compiler falls off the SIGSEGV (rc=139) immediately after the generic IR stage, before registers - []. The road is dead end
- In the framework Xcode (`GPUToolsCore`, `GPUDebugger.ideplugin`) are named `MTLPipelineOptionPrivateCompileTimeStatistics`, `MTLPipelineOptionPrivatePerformanceStatistics`, `processPipelinePerformanceStatistics:…`, the text is "Max theoretical occupancy", "Low Occupancy Due To Resources Pressure", "Reduce registers/threadgroup memory usage to increase your occupancy.", `Bottlenecks_RegisterSpill`,? `GTMTL4PipelineOptions` field `maxNumRegisters` — [file Apple] (binary strings)
- **The working way.** `newComputePipelineStateWithDescriptor:options:(1<<18) reflection:` fills `reflection.performanceStatistics` with a dictionary with keys: `Temporary register count`, `Uniform register count`, `Spilled bytes`, `Thread invariant spilled bytes`, `Constant calculation phase present`, `Constant calculation temporary register count`, `Instruction count`, `ALU instruction count`, `FP32/FP16/INT16/INT32 instruction count`, `Branch instruction count`, `Texture reads/writes instruction count`, `Wait instruction count`, `Threadgroup load/store/atomic instruction count`, `Device load/store/atomic instruction count`, `ComputeBufferPrefetch`, `Compilation time in milliseconds`, `Remarks` (YAML remark LLVM) — [ measurement].  24 bit in the same brute down `MTLCompilerService` (`XPC_ERROR_CONNECTION_INTERRUPTED`): go through bits is not necessary, you only need to 18
- Xcode 13  GPU frame debugger shows the number of registers for each render, tile and QQ compute PSO — [dock, WWDC21 10153](https://developer.apple.com/videos/play/wwdc2021/10153/)

** SSAO and Neighborhood Numbers G13S** — [measured ], MSL is taken from Tempest `~/.cache/gothic-ai/base/derived/msl/msl-c8f708e359624f87.bin` cache (collected by 2026-11-07 23:18,  `hitV` version in `packHalf2x16`, 13×64 words):

| kernel | temp (32 bit) | uniform | spilt, B | TG-memory, b | instruction | FP32 / FP16 / INT16 | texture readings/expectations | TG load / store / atomic |
|---|---:|---:|---:|---:|---:|---|---|---|
| `ssao.comp` | **36** | 59 | 0 | **3344** | 515 | 209 / 80 / 57 | 7 / 4 | 6 / 18 / 3 |
| `ssao_blur.comp` | 36 | 25 | 0 | 1808 | 302 | 103 / 15 / — | 2 / 2 | — |

 SSAO has a "constant calculation phase" on the 24 temporal register and 80 instructions (`agc.main.constant_program`): it is a prologue that counts the expression streams uniform for all and puts them in the uniform registers. `ComputeBufferPrefetch = promoted`: push-constants (`proj`, `projInv`) are loaded into uniform registers and stream registers do not occupy the. The `Threadgroup memory` key in the dictionary is equal to 0, and `staticThreadgroupMemoryLength` in PSO — 3344: static memory is not considered by the dictionary. Register allocator remarks: `LoopSpillReloadCopies` (2 copies in a loop), `SpillReloadCopies` (9 copies in function). The initialization cycle on 13 iterations is deployed in its entirety, the cycle on 4 samples is partially deployed, in 2 times - [ frozen]

**Number of instructions for basic blocks SSAO** ( `asm-printer/InstructionMix`)is a replacement of the M1 — [ measurement]:

| Area of code | instruction |
|---|---:|
| constant prologue (`constant_program`) | 80 |
| `main`: entrance (dimensions, `depthPix`, center of depth, `unproject`) | 60 |
| `if(valid)`: `reconstructNormal` + base `tangent` | 80 |
| sample: Hammersley, `sqrt`×2, `sin`/`cos`, `tangent*h`, `project` (`for.body.i`) | 46 |
| sample: `readZ` and hit check (`if.end33.i`) | 12 |
| hit: `unproject`, distance, `addHit` with read-write `hitV` (`if.then37.i`) | 52 |
| slip-up: `addMis` (`if.else38.i`) | 22 |
| second sample of the expanded pair: preparation (`cleanup.i`) | 46 |
| `isSolved` with atoms and barriers, to iteration | ~30 |

Total flow: constant part about 140–220 instructions, the sample 80–110, and in the divergent SIMD group, where both branches are executed, up to ~132 — [ measurement + output]

**Calibration of units and thresholds** — []: Kernel holds N living values through a cycle.

| Living values | temp float | maxT float | temp half | maxT half |
|---:|---:|---:|---:|---:|
| 16 | 24 | 1024 | 12 | 1024 |
| 32 | 40 | 1024 | 20 | 1024 |
| 64 | 72 | 704 | 36 | 1024 |
| 96 | 104 | 512 | 52 | 1024 |
| 128 | 128 + spit 192 B | 384 | 68 | 768 |
| 160 | 128 + spit 416 B | 384 | 84 | 576 |
| 256 | 128 + spit 1024 B | 384 | 128 + spit 64 B | 384 |

`Temporary register count` it is considered in 32-bit registers, half the accuracy is half. Maximum - 128 registers (256 halves), then spilt.  `maxTotalThreadsPerThreadgroup` steps are the same as the Alyssa Rosenzweig table if its "registers" are considered halves: ≤104 → 1024, 144 → 704, 192–208 → 512, 240–256 → 384 — [RE, Asahi part III](https://alyssarosenzweig.ca/blog/asahi-gpu-part-3.html)

**Summary of all 100 compute cache kernels** — [measurement]: 91 kernel holds `maxT=1024` with temp ≤ 48This is in line with the rough check in [report 2026-11-07](../../../../reports/engine/2026-11-07-shader-optimisation/README.md). Above 52 regs are radial and RTSM kernels (`vbo-ibo-…-topLevelAS`: 112–128 temp,  304–704)B spilt, `textureSm1-skyLUT-probesLightingPrev-gbufferDiff-gbufferNorm` (68 temp, 9232 B TG), `rayData-depth-result` (72 temp), `pos-vLights-dbgImage-lightTiles` (84), `pos-morphId-…-rtsm` (84). With a small number of registers, stacks are used `push-outImage-depth-gbufNormal` and `nodeData-push-outImage-depth-gbufNormal` (by 304 B at 48 and 40 temp), `bvhData-…-gbufHit` (176 B): These are stack arrays, not register pressures. Kernel `mip0…mip7` (8×8) does 32 reading textures at 32 expectations, meaning no reading overlaps with another

** M1 meters and their formulas.** The definition file that Apple puts to G13X: `/System/Library/Extensions/AGXMetalG13X.bundle/Contents/Resources/AGXMetalStatisticsExternalA14X-derived.js` — [file Apple](file:///System/Library/Extensions/AGXMetalG13X.bundle/Contents/Resources/AGXMetalStatisticsExternalA14X-derived.js)
- Counters for compute: `Compute Occupancy`, `ALU Limiter` / `ALU Utilization`, `F32 Utilization`, `F16 Utilization`, `IC Utilization` / `IC Limiter`, `SCIB Utilization`, `Texture Sample Limiter` / `Utilization`, `Texture Cache Limiter`, `Texture Cache Miss Limiter`, `Texture Cache Read Miss Rate`, `Threadgroup/Imageblock Load Limiter`, `Threadgroup/Imageblock Store Limiter`, `Threadgroup Atomic Limiter`, `Kernel Predicated Out ALU Percentage`, `Buffer Read Limiter`, `GPU Last Level Cache Limiter`, `Lossless Compressed Texture Samples %`, `Compression Ratio of Texture Memory Read`, `USC L1 Cache Miss Rate`
- `ALULimiter = (work_norm + stall_norm)·2/num_cores`, `ALUUtilization = work_norm·2/num_cores`: limiter is work plus downtime
- `F32Utilization = 32·X·4/(128·num_cores)`, `ICUtilization = 32·X·4/(32·num_cores)`: in the pipeline of whole and complex operations (IC), the denominator is 4 times smaller than that of the F32
- `ComputeOccupancy = X_norm/(768·num_cores)`; description "how many compute shader simdgroups are concurrently running in the GPU relative to the GPU’s maximum number of concurrently running simdgroups"
- `Kernel Predicated Out ALU Percentage` — «Percentage issued ALU operations predicated out due to divergent control flow in the compute shader»
- Definitions of the limiter and disposal of Apple: "Utilization is the work done… as the percentage of the hardware block's peak… Limiter… includes both work and stalls" — [dock, Tech Talk 111374](https://developer.apple.com/videos/play/tech-talks/111374/)

**Line price**
- Shader Cost Graph with annotation of each line, Performance Heat Maps (cost, flow divergence, number of instructions per thread) Shader Execution History and new employment meters (`Occupancy Manager Target`, `Shader Launch Limiter`, L1 eviction rate) – Xcode 15, "available for Apple family 9 GPU", that is, M3 and A17 Pro — [dock, Tech Talk 111374](https://developer.apple.com/videos/play/tech-talks/111374/)

**Sample code** — [measurement];  `clang -fobjc-arc -framework Foundation -framework Metal` is collected, the MSL file is entered from the cache Tempest:

```objc
id<MTLLibrary> lib = [dev newLibraryWithSource:src options:[MTLCompileOptions new] error:&e];
MTLComputePipelineDescriptor* d = [MTLComputePipelineDescriptor new];
d.computeFunction = [lib newFunctionWithName:@"main0"];
d.maxTotalThreadsPerThreadgroup = 64;                 // like Tempest: localSize
MTLAutoreleasedComputePipelineReflection r = nil;
id<MTLComputePipelineState> p = [dev newComputePipelineStateWithDescriptor:d
    options:(MTLPipelineOption)(1ull<<18) reflection:&r error:&e];   // private-bit
NSDictionary* s = [(id)r valueForKey:@"performanceStatistics"];
// s[@"Temporary register count"], s[@"Spilled bytes"], s[@"Remarks"], p.staticThreadgroupMemoryLength
```

### Inferences
- **Employment model G13.** Below is the output from two RE sources and calibration, not a document Apple. Register file about 208 KB per kernel ([Turner](https://github.com/philipturner/metal-benchmarks); Alyssa: "208 KiB"), up to 3072 streams (96 SIMD groups) per core ([Turner](https://github.com/philipturner/metal-benchmarks): "384–3072"; [Alyssa](https://alyssarosenzweig.ca/blog/asahi-gpu-part-3.html): "24576 = 1024 * 24 simultaneous threads"  8 cores M1), threadgroup memory around 60 KB per core ([Turner](https://github.com/philipturner/metal-benchmarks)). Registers are distributed at the peak of the entire shader ([dock, Tech Talk 111375](https://developer.apple.com/videos/play/tech-talks/111375/)). From here the ceiling is down registers -212 992 / (temp·4·32)⌋ SIMD-groups by threadgroup-memory — ⌊61 440 / TGgroups × SIMD group:

  | Variant SSAO | register ceiling, SIMD/core | ceiling on TG memory, SIMD/kernel | result 96 |
  |---|---:|---:|---:|
  | before packaging: 6400 B + 16 | 46 | 9 group × 2 = 18 | 18 (19 %) |
  | now: 3328 + 16 = 3344 B, 36 temp | 46 | 18 × 2 = 36 | **36 (37 %)** |
  | 8-bit grid: ~1808 B, 36 temp | 46 | 33 × 2 = 66 | 46 (48 %) |
  | "four readings in a" pack (in my version 56 temp) | 29 | 36 | 29 (30 %) |

  The history of the project lies on the model. 18 → 36 SIMD  −0,33…−0,76 ms, 36 → 46 – nothing 36 → 29 made the frame worse on 0,4…1,8 ms. Turner the ALU "maxes out at 24 simds/core". Conclusion: SSAO rested on employment only up to ~30–36 SIMD per core. Further reduction of registers or TG memory will not do much by itself.
- **What does it mean to have "28 % employment".** The 768 constant in the formula is similar to 3072/4, that is, the count is four streams;  100 % = 96 SIMD per core  28 % ≈ 27 SIMD on average over the old block compute. It's below the ceiling SSAO (36) as expected: the block was essentially single-threaded dispatch Irradiance and Exposure. Conclusion: the block indicator cannot be attributed SSAO.
- **Rough price ALU.** 1,66 million streams × ~3–4,5 thousand instructions ≈ 5–7·10⁹ flow-instruction. The kernel gives 4 SIMD instructions per clock (4 of the scheduler, [Turner](https://github.com/philipturner/metal-benchmarks)): 16 nuclei 128 × ~1,3 GHz ≈ 2,7·10¹² in a second that is ~2–2,6 ms only for the output at one clock instruction. Complex operations are carried out on the IC pipeline with four times less throughput, and the sample table, which took part of them, gave nothing. So ALU is not the main limiter, but it is not a trifle.  ~1,3 GHz frequency not checked here.
- **The order of measurement on this Mac.**
  1. Breakdown (18 bit) – registers, spins and instructions for blocks of each variant before the frame is measured. It's seconds and it doesn't require free time Mac.
  2. Counters, but separate for SSAO. After transfer, SSAO and blur go with their compute encoder before shadow maps (`renderer.cpp:926`),  Metal System Trace can be read separately from the rest compute. To separate SSAO and blur at the time of measurement, you can temporarily put the end of the encoder between them.
  3. Limiter/Utilization pairs: ALU, IC, Texture Cache Miss Limiter, Threadgroup Load/Store/Atomic Limiter, Kernel Predicated Out ALU %, Compute Occupancy.
  4. The variant that raises registers, check by the ceiling table above: with TG = 3344 B, registers can be raised to ~46 temp without loss of employment.
- **Useful flag in Tempest.** `JIVAT_PSO_STATS=1`: in `MtCompPipeline` and `MtPipeline`, when a PSO cache misses, create a pipeline with a 18 bit and write registers, spins and TG memory to the journal. It'll close the fragmented shaders that my sample didn't touch. Debugging only: the option is private.

### Gaps
- There is no G13 native disassembler from Apple. The `__compute` section could be disassembled by the [applegpu](https://github.com/dougallj/applegpu) (Python) disassembler, but I didn't run third-party code. It is not known whether it will be enough markup to find the boundaries of functions in the Mach-O Apple.
- Whether the 18 render piplins (`MTLRenderPipelineReflection.performanceStatistics`) is not verified.
- Is there a limit on G13 to the number of simultaneous threadgroup per kernel, found not. If there is, 8×8 (2 SIMD) groups can rest on it before memory.
- How often a "constant phase" is performed (once on dispatch, once per group or otherwise), Apple is not described. V Mesa for AGX there's a prologue (preamble) who writes uniform-Registers ([Mesa MR 20562](https://gitlab.freedesktop.org/mesa/mesa/-/merge_requests/20562), [MR 272](https://gitlab.freedesktop.org/asahi/mesa/-/merge_requests/272)), but the run rate on AGX was not clearly found.
- Does the Xcode (Shader Cost Graph) line profiler work on M1, Apple doesn't write; only the family is documented 9.
- The size of L1 texture was not found on G13.  Turner has only 8 KB L1 data per core.

## 2. `maxTotalThreadsPerThreadgroup`, `[[max_total_threads_per_threadgroup]]`, group size, SIMD 32 and quadrants

### Takeaway
The declared limit affects the distribution of registers only for heavy shaders: the compiler does not exceed the budget, which gives the ordered number of threads.  SSAO with 36 registers has the value of 32, 64, 128, or 1024 don’t change anything. `threadGroupSizeIsMultipleOfThreadExecutionWidth`  SSAO code does not change. Group size is important not through registers, but through barriers how (much is it SIMD waiting for each other) TG- group and form memory SIMD (8×4 pixel 8×8).

### Cited Findings
- Tempest  `setMaxTotalThreadsPerThreadgroup(localSize)` and `setThreadGroupSizeIsMultipleOfThreadExecutionWidth(false)` for each compute Pipeline (`mtpipeline.cpp:214–215`) — [code](../../../../Jivat/lib/Tempest/Engine/gapi/metal/mtpipeline.cpp)
- Apple:  0 Metal is the limit for the "based on the device's capabilities and the compute shader's memory usage"; the value must be the same as the attribute `[[max_total_threads_per_threadgroup]]`; "Metal may lower the thread limit… which can reduce runtime performance". The distribution of registers is silent page — [dock](https://developer.apple.com/documentation/metal/mtlcomputepipelinedescriptor/maxtotalthreadsperthreadgroup)
- Kernel with 128 live float without limit gets 128 temp (with spilt) and `maxT=384`; with the limit 512 — 104 temp and `maxT=512`; limitlessly 256/64/32 — 104–124 temp. Kernel with 96 float: 104 temp without limit and at 512,  80 at 64 and 32 — []
- SSAO  32, 64 and 128 are the same 36 temp;  32 on 5 instructions are smaller (510 vs. Q 515). `threadGroupSizeIsMultipleOfThreadExecutionWidth = YES` it does not change the registers or the number of instructions SSAO and blur — [measurement]
-  SDK macOS 26 has `requiredThreadsPerThreadgroup` in `MTLComputePipelineDescriptor`, `MTLFunction`/`MTLLibrary` and tiled piplins (`MTLComputePipeline.h:151`, `API_AVAILABLE(macos(26.0))`) — [file Apple](file:///Applications/Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk/System/Library/Frameworks/Metal.framework/Headers/MTLComputePipeline.h)
- SIMD-group 32 flow; on the kernel of the 4 scheduler, each gives one instruction per clock of one SIMD group — [RE, Turner](https://github.com/philipturner/metal-benchmarks)

### Inferences
- **Limit.** For 8×8 Tempest is already transmitting 64. There is no point in lowering the SSAO limit. Raise registers (for example, to read a step forward) to ~46 temp, and employment will not fall as long as the ceiling holds TG memory 3344 B (partition 1).
- **8×4 (one SIMD per group).**  `threadgroup_barrier` Barrier Synchronizes One SIMD, Compiler Cuts 5 Instructions. TG-the group memory falls by half (1680 B), and the groups on the core are twice as many – the same ceiling 36 SIMD. Plus, don’t expect a second SIMD on each of the 26 barriers. Minus: An unknown limit on the number of groups per core may appear. If we leave the barriers, it's a cheap experience.
- **16×8 or 32×1.** 16×8 — 4 SIMD they wait for each other at each barrier, TG per group doubles, the ceiling is the same: worse. 32×1 — SIMD becomes a 32×1 string, and the depth samples lose two-dimensional locality: worse for the cache. For SSAO, leave 8×8 or switch to 8×4.
- **Squares in compute.**  Metal Quadrant – 4 sequential streams of SIMD group. With 8×8 group and linear index x + 8y, it is the 4×1 band of the pixel, and SIMD is the block 8×4. This is a conclusion from linear numbering, I did not check it in the documentation.
- **`requiredThreadsPerThreadgroup`** limits: The compiler knows the exact size. I have not measured the benefits of it, and API is available only with macOS 26.

### Gaps
- Why the 96 float kernel has fewer registers at the 64 limit (80 vs. 104) rather than more: this is the scheduler heuristic, no documentation.
- Whether there is a gain from `requiredThreadsPerThreadgroup`, not verified.

## 3. 16  `half` and `short` on G13, courses and conversions; transfer parts of SSAO to `half`

### Takeaway
 M1 fp16 and fp32 FMA are at the same speed, the gain of fp16 – only in registers and memory. The `half` value occupies exactly half of the 32-bit register conversions between 16 and 32 bits, RE and Apple, usually free. For SSAO Current fp16 it will not give you anything: registers do not limit the (ceiling holds the keys TG-memory), and the compiler already holds the indexes in 16-bit wholes (57 instruction INT16). fp16 it is worth spending on kernels and fragmented shaders with temp > 52 if they come in the default frame.

### Cited Findings
- M1 and A15: F16 FMA — 256, F32 FMA — 256 operations per stroke of the core; F16 add — 128, F32 add — 128.  A14 F32 FMA is twice as slow (128) — [RE, Turner](https://github.com/philipturner/metal-benchmarks)
- Delays and bandwidth in strokes: FFMA16/FFMA32 — ~2,2; RECIP32 — 6; RSQRT32 and SQRT32 — 8; SIN32 — 14,28; SIN16 — 13,56; IMUL32 — 4; CONVERT(F→I32) — 4 — [RE, Turner](https://github.com/philipturner/metal-benchmarks)
- «Free conversions between 16-bit and 32-bit»; «The optimizer folds size conversion instructions into uses and definitions»; «every thread can access up to 256 half-word registers» — [RE, Alyssa](https://alyssarosenzweig.ca/blog/asahi-gpu-part-3.html)
- Registers `r0…r127` half-hearted `r0l…r127h`, uniform-Registers `u0…u255` half-hearted;  32-bit results have denormals reset to zero, 16-bits do not — [RE, Dougall Johnson](https://dougallj.github.io/applegpu/docs.html)
- "Half and short types also require less energy and might achieve higher peak rates… type conversions are usually free"; `ushort` enough for positions in the group and for the grid to 8K–16K — [dock, WWDC21 10153](https://developer.apple.com/videos/play/wwdc2021/10153/)
- FP16 "use fewer registers than their FP32 equivalents" and reduces buffer traffic — [dock, Tech Talk 111375](https://developer.apple.com/videos/play/tech-talks/111375/)
- 32 living `half` — 20 temp, 32 `float` — 40 temp; 96 `half` — 52 temp and `maxT=1024`, 96 `float` — 104 temp and `maxT=512` — [ measurement]
-  SSAO already has 80 instructions FP16 and 57 INT16 from 515,  blur — 15 FP16 — [ measurement]. The compiler narrows the types where it can.
- Project: TAA in `half` shot −0,33 ms, and `E[c²] − mean²` moments in `half` break; `mediump`  MSL does not reach, you need `float16_t` — [report 2026-11-05](../../../../reports/engine/2026-11-05-shader-compile/README.md)

### Inferences
- ** SSAO can be translated into `half` ** (accuracy, inference:)direction of `h` from the hemisphere, weight `distW`, calculation of the `pyramidUV/pyramidId`,  `occlusionAll` drive (sum ≤ 25 of cells by ≤ 2, 1/1024 accuracy sufficient), `f0`. **No:** depth `z`, `at1`, `pos0`, `pos2`, `dp` (difference of close world coordinates), matrixes. Savings of the order 4–8 temp.  TG 3344 B does not raise employment; it will only lift if the TG memory goes below ~2,6 KB (then the ceiling is set by registers). Don't do it separately.
- **Where fp16 will pay off.** Kernels with temp > 52 from the vault, if they are in the default frame lighting samples (68 temp, 9232 B TG), `rayData-depth-result` (72), tile lighting (84). And especially fragmentary `light.frag` and `main.frag`, which are not yet measured. First the flag `JIVAT_PSO_STATS` or Xcode Pipeline Statistics.
- **Sam Sam Sammy `sin`, `cos`, `sqrt`**  8–14 clocks are on the IC pipeline, but the sample table has already removed them without winning. So the sampling path doesn't rest on them.

### Gaps
- Conversion prices half↔float table-y Turner no; free: "from" Alyssa and Apple, without numbers.
-  `simd_*` reductions in fp16 to M1 (that they are slower than fp32) were not found this time; the statement is only in the [draft report](../../../../reports/engine/2026-11-05-shader-compile/README.md).

## 4. What does SPIRV-Cross do with code, what does it harm, and whether to write MSL with your hands

### Takeaway
For SSAO code SPIRV-Cross it doesn't hurt: global `Private`-variables (`tangent`, `occlusionAll`, `hits`) become local variables `main0` with `thread&` links in built-in functions and go completely to registers (0 alloca, 0 spilt). Push-the constants are in the uniform registers. One thing is really lost: the `[[loop]]`, `[[dont_unroll]]` and `[[unroll]]` cycles are not being prompted by MSL   Apple compiler decides itself (SSAO: internal cycle deployed ×2). Writing MSL with your hands for SSAO makes little sense: the necessary techniques (SIMD, suffles) are expressed in GLSL via `GL_KHR_shader_subgroup_*`and SPIRV-Cross transfer them into `simd_*`/`quad_*`.

### Cited Findings
- Tempest calls `CompilerMSL` with the macOS, `msl_version` over the device (≤ 3.1, `mtdevice.mm:40`), argument buffers tier 2 at non-uniform indexing, `readwrite_texture_fences = false` at MSL ≥ 2.0. `newLibrary` is called by default with `MTL::CompileOptions`  (`mtshader.cpp:27–50, 244–249`) — [code](../../../../Jivat/lib/Tempest/Engine/gapi/metal/mtshader.cpp)
- MSL each shader is on the disk in the Tempest (`<JIVAT_BASE_CACHE>/derived/msl/msl-<хеш>.bin`, text + anchors) — [cache-report MSL](../../../../reports/engine/2026-11-03-streaming-optimisation/msl-cache.md);  100 compute kernels - [ measurement]
- MSL SSAO: scatter-wrapped `spvUnsafeArray<T,N>`; `hitV` — `threadgroup spvUnsafeArray<spvUnsafeArray<uint,64>,13>`; global GLSL variables are declared within `main0` and transmitted as `thread float3x3& tangent`, etc.; matrix is copied `float4x4 param = _492.proj;`; function `always_inline`; `fast::normalize`, `fast::max`; barriers `threadgroup_barrier(mem_flags::mem_threadgroup)`;  `atomic_fetch_max_explicit` and `atomic_fetch_add_explicit` atoms on threadgroup — []
- The flags that AGC compiles SSAO: "Object fast-math flags: {nonan=1, noinf=1, nosignedzero=1, allowrcp=1, unsafealgebra=1}", "SimplifyGenericIR: 0 alloca's" — [ Metering, Status File AGC]
- `Uniform register count = 59`, `ComputeBufferPrefetch = promoted`, `Spilled bytes = 0` — [measurement]
- None of them 100 there's no cache kernels `#pragma` cycles, there's only `#pragma clang diagnostic`. Macros `SPIRV_CROSS_UNROLL [[unroll]]` / `SPIRV_CROSS_LOOP [[dont_unroll]]` SPIRV-Cross lead out only GLSL (`spirv_glsl.cpp:949–950`),  `spirv_msl.cpp` processing is not `LoopControl`  — [measurement; code](../../../../Jivat/lib/Tempest/Engine/thirdparty/spirv_cross/spirv_glsl.cpp)
-  AGC: `loop-unroll PartialUnrolled` ×2 (internal SSAO), `FullyUnrolled` 13 iterations ( `hitV`) — [ measurement]
- SSAO prohibited Deployment (`#pragma clang loop unroll(disable)`) — 32 temp, 380 instructions; full-span 32 temp, 778 instructions 9 readings, 6 expectations – [ measurement]
- SPIRV-Cross translates subgroup operations into `simd_is_first`, `simd_all`, `simd_any`, `simd_prefix_inclusive_*`/`exclusive_*` and `quad_broadcast` (`spirv_msl.cpp:15575, 16525–16628`) — [code](../../../../Jivat/lib/Tempest/Engine/thirdparty/spirv_cross/spirv_msl.cpp)
-  `CompilerMSL::Options` options that Tempest does not touch `fixed_subgroup_size`, `emulate_subgroups`, `force_native_arrays`, `invariant_float_math` (default false), `use_framebuffer_fetch_subpasses`, `agx_manual_cube_grad_fixup` (`spirv_msl.hpp:321–517`) — [code](../../../../Jivat/lib/Tempest/Engine/thirdparty/spirv_cross/spirv_msl.hpp)
-  subgroup, `textureGather`, or `float16_t` extensions are already found in the `scalar_ops.glsl`, `rtsm/*`, `swrt/*`, `taa_resolve.frag`, `shadow_sampling.glsl`, `light.frag`, `probe_ambient.frag`, `probe_lighting.comp`, `surf_lighting.comp` — [code](../../../../Jivat/shader)

### Inferences
- **Loss of cycle clues** — single systemic defect in the path GLSL → MSL. Treated by editing `CompilerMSL`: in the cycle header with `LoopControlDontUnrollMask` output `#pragma clang loop unroll(disable)`, with `UnrollMask` — `unroll(full)`. It affects `fog.frag` (`[[dont_unroll]]`) and `ssao.comp` (`[[loop]]`). The win itself is not guaranteed: SSAO partial sweep is the second sample in flight with +4 registers, useful for the first time.
- **Stack arrays** — the main source of spilt in our kernels: 304 B at 40–48 temp.  GLSL is an array with a dynamic index; SPIRV-Cross he does not create it, but carries it as it is. Check which of these kernels are in the frame by default: Judging by the binding names (`push-outImage-depth-gbufNormal`, `nodeData-…`, `bvhData-…`), this is the tracing that is off on Mac.
- **MSL hand-to-hand SSAO** pay off. For blur, too. Benefits of manual MSL: `texture2d<half>` (sampling directly in `half`), `ushort2` for coordinates  `#pragma` exact scans, `simd_shuffle` with arbitrary track number. Everything except pragma is in GLSL: `float16_t`, `GL_KHR_shader_subgroup_shuffle`, `GL_EXT_shader_16bit_storage`. The hand-held shader next to GLSL is two sources of truth, and we have Vulkan as control.
- **`invariant_float_math`** switched off – fast-math is effective.  [report 2026-11-07](../../../../reports/engine/2026-11-07-shader-optimisation/README.md) risk remains: `nonan=1` could throw out checks `isnan`.

### Gaps
-  `LoopControl` added to MSL in new SPIRV-Cross upstream versions, not checked.
- How SPIRV-Cross is going with `GL_KHR_shader_subgroup_shuffle` and `shuffle_relative`  MSL for macOS (in `simd_shuffle` or emulation) I didn't check the code.

## 5. Quads and SIMD: Sharing Neighboring Data, Barrier-Free Voting

### Takeaway
The most promising technique for SSAO is to replace `isSolved` (3 barrier and 2 atoms with iteration 26 barriers per group) and `shMaxSteps` (atomic + barrier) voting within SIMD group (`subgroupMax` / `subgroupAny` → `simd_max` / `simd_any`). Then each SIMD exits the cycle itself, and there are no barriers to the cycle. Registers are the same (36), instructions are smaller. Reuse of depth readings for normal through shuffles in the current form is impossible: the neighboring half resolution stream looks at the 2 of the depth pixel sideways, and `reconstructNormal` reads on the pixel 1.

### Cited Findings
- SIMD broadcast/shuffle_rotate 32 bit: 2,04 bandwidth, ~3,7 clock delay; ballot — 2,02 / 4,27; quad broadcast/shuffle — 2,01 / ~2,8; suffix capacity inside SIMD — 256 B per beat to core — [RE, Turner](https://github.com/philipturner/metal-benchmarks)
- `icmp_ballot`/`fcmp_ballot` build a mask of active streams with a true comparison and send it to active streams — [RE, Dougall Johnson](https://dougallj.github.io/applegpu/docs.html)
-  SSAO with `isSolved` via `simd_max` + `simd_any` (without shared memory and loop barriers) 36 temp, 495 instructions instead of 515, TG load 3 instead of 6, TG store 16 instead of 18,  11 branching instead of 12 — [ measurement]. The `shMaxSteps` barrier is left in this version.
- `reconstructNormal`: `uvL/uvR = uv ∓ 2/depthSize` in coordinates NDC is ±1 depth pixel in texture coordinates, and the center of the neighboring half resolution stream is `2·depthPix` neighbor, that is, +2 pixel depth (`ssao.comp:186–195, 226–231`) — [code](../../../../Jivat/shader/ssao/ssao.comp)
- `ssao_blur.comp`:  8×8, `shared vec2 samples[LANE_SIZE][LANE_SIZE]` and `shared uint sSsaoMax`, 1808 B, 36 temp — [code](../../../../Jivat/shader/ssao/ssao_blur.comp); [measurement]

### Inferences
- **Voting SIMD instead `isSolved`.**
  - What is changing: the decision criterion is considered to be 32 streams (block 8×4) loosely 64. In 32 streams on SIMD, this is the natural "group". The rule "less than 4 of unresolved streams" is converted to `subgroupBallot` + `bitCount < 4` or `subgroupAny`. View to check: adaptability noise will become blocks 8×4 instead 8×8.
  - What goes away: 24 barrier, waiting for second SIMD on each, 2 atom on iteration.
  - Cycle: `i < shMaxSteps` is replaced by `i < subgroupMax(maxSteps)`, no barrier is needed at the beginning. SIMD-the whole group from the sky (`maxSteps = 0`) comes out immediately.
  - It is one of the few techniques that cuts the chain of expectations, not arithmetic.
- **Normal.** Options:
  - () a read `gbufNormal`, one reading instead of four, and ~80, the instructions of the block `if(valid)`. But this is a shading normal with normal maps, not geometric: the view changes, take a couple of frames;
  - () b ±2 pixel base and neighbour depth via `subgroupShuffle` (tracks ±1 over x, ±8 by y inside 8×4), with spare reading at the edge SIMD. This is the branch divergence, and the savings are only in the prologue, which is ~5 % of the instructions. Not a priority.
- **Blur.** Horizontal neighbors can be shuffled (tracks ±1), vertical ones ±8, but the halo between SIMD groups and groups still requires shared memory. Winnings: Less TG traffic, no more employment (1808 B 66 SIMD). Blur  0,8–1,6 ms, separate experience.
- **`textureGather`**  SSAO is not suitable: the neighbors are normal not adjacent (±1 pixel through the center), and the samples of the hemisphere are random.

### Gaps
- How much `threadgroup_barrier` costs on G13 in clocks, found neither Turner nor Dougall: barrier semantics in applegpu documents are marked as `TODO()`.
- Whether SPIRV-Cross retains `subgroupBallot` and `subgroupMax` semantics when the incomplete SIMD group is on the edge of the screen, we did not check on our code.

## 6. Tail's memory: imageblocks, tile shaders, memoryless; what can be leaked in our frame

### Takeaway
Tail memory lives only inside a single render encoder; compute-dispatch it doesn't divide. SSAO by nature - random access with a large radius, it does not fit the tile. Only passages that read the same pixel (elemental) can be usefully merged, and only in one render encoder.  Tempest for Metal has no memoryless, no tiles shaders, no framebuffer fetch.

### Cited Findings
- "Tile memory is actually persistent across draw passes within one render command encoder"; compute-dispatch tiles do not divide memory; element filters in fragmentary functions, filters with neighbors inside the tile in tile shading, convolutions and scatter/gather in the compute; memoryless dweller "only within encoder lifetime"; example Apple: Pass merging reduced memory traffic by 62 % (2,16 GB → 810 MB per frame 4K) — [dock, WWDC21 10153](https://developer.apple.com/videos/play/wwdc2021/10153/)
- Lossless compression does not work with `PixelFormatView`, linear and buffer textures; non--private texture — `optimizeContentsForGPUAccess` — [dock, WWDC21 10153](https://developer.apple.com/videos/play/wwdc2021/10153/)
- Backend Metal Tempest there's no mention of it `Memoryless`, tile- or imageblock-API (search `gapi/metal/`) — [code](../../../../Jivat/lib/Tempest/Engine/gapi/metal/)
- The project has already been disassembled: G-buffer in the memory of the tile is impossible without rearranging the frame (all buffers are read later, between GBuffer and light is standing SSAO); transparent can not be merged (`Material::Ghost` writes depth); the merging of Sun&Moon/Multiply encoders / reflections / fog did not give a win — [report 2026-11-07](../../../../reports/engine/2026-11-07-shader-optimisation/README.md)

### Inferences
- **SSAO in tiles, no**: the sample radius in pixels (up to hundreds in close geometry) is larger than any tile.
- **Candidates in the frame** (conclusion):
  - fog and reflections over `sceneLinear` if they are reading only their pixel scene framebuffer fetch (`[[color(n)]]`,  SPIRV-Cross — `use_framebuffer_fetch_subpasses` for subpass input) will remove reading `sceneLinear` as textures.  subpass input in Tempest (Vulkan) and their translation  Metal – a lot of work on the 0,5–0,8 ms ceiling;
  - intermediate buffers that live inside a single encoder, such as memoryless. There are no such changes after the editing of "RCAS in" tonmapping.
- **Imageblocks in conventional compute kernels**  render-pass, judging by WWDC21, do not make sense: tiles dispatch are only inside the render-encoder.
- Conclusion: tiles memory now gives the least per unit of work. Its place is in the future rearrangement of the frame (GBuffer + light in the same encoder with SSAO in the previous frame or at the depth of the prepass), and not in point edits.

### Gaps
- Can tile dispatch (`dispatchThreadsPerTile`) in our frame replace a separate compute pass, specifically did not understand WWDC21 of this API does not show, the MSL specification for imageblocks this time did not read.

## 7. Encoders and overlap: Sequential and parallel dispatch, hazard tracking, one or two queues

### Takeaway
 Tempest for Metal `barrier()` is empty, and synchronization provides automatic tracking of Metal hazards at the resource level. Compute-encoders are created by consecutive (serial). The overlap works between encoders of one queue – this was shown by the transfer of SSAO before the shadow maps (−0,4…−0,5 ms). Within one serial compute encoder dispatch-and never overlap, so single-threaded essentially dispatch (Exposure, Irradiance) hold all the GPU. Second line for the closure is not necessary.

### Cited Findings
- `MtCommandBuffer::barrier(...) { // nop }` (`mtcommandbuffer.cpp:299–301`); compute-the encoder is created by `impl->computeCommandEncoder()`, without `MTLDispatchType` (`mtcommandbuffer.cpp:386–390`); new encoder for each type change (render/compute/blit) — [code](../../../../Jivat/lib/Tempest/Engine/gapi/metal/mtcommandbuffer.cpp)
- Buffers are created with `MTL::HazardTrackingModeDefault` (`mtbuffer.cpp:23`), textures – without explicit mode, that is, with tracking by default; queues - `queue` and `uploadQueue` (`mtdevice.h:313–314`) — [code](../../../../Jivat/lib/Tempest/Engine/gapi/metal/)
- `MTLDispatchType.serial` — "dispatch encoded commands serially during your pass", `.concurrent` — "concurrently" — [dock](https://developer.apple.com/documentation/metal/mtldispatchtype)
- Tracked resource Metal "automatically delays write operations until previous read operations finish, and prevents subsequent commands from running until write operations complete"; "Hazard tracking provides automatic safety at the cost of some runtime overhead";  `untracked` should be synchronized with the barriers, fences, events — [dock](https://developer.apple.com/documentation/metal/mtlhazardtrackingmode)
- Transfer SSAO before shadow maps: −0,5 ms in the market, −0,4 in the forest, in the interior (without shadow maps) - in noise; "Irradiance  Exposure – one group at a time GPU" — [report 2026-11-07](../../../../reports/engine/2026-11-07-shader-optimisation/README.md)
- Few streams - a separate cause of low employment: cores starve if there is little work to fill GPU — [dock, Tech Talk 111374](https://developer.apple.com/videos/play/tech-talks/111374/)

### Inferences
- **Where else can the closure help** (output, one measurement for each):
  - (a) Exposure and Irradiance are essentially dispatch single-threaded in their encoder placed next to the top work (shadow maps VSM, GBuffer) or before SSAO to allow the resource tracker to overlap. It's the same thing that's already worked with SSAOwithout modification in Tempest;
  - () b the LUT fog shadows (`fogLut`, `cloudsLUT`, `tLUT`) independent of the maps are also in front of the shadow maps, separately from the fog shading that depends on them;
  - () c parallel dispatch (`MTLDispatchTypeConcurrent`) for a compute block where unbound kernels are. You need to implement `barrier()` in Tempest as `memoryBarrierWithScope`/`memoryBarrierWithResources` for such encoder. This is a risk of racing and editing all the places where "now works itself". Then, after (a) and (b,)they will not be able to do it.
- **Untracked and fences** it is not for GPU’s sake, but where the resource tracker creates false dependencies. For example, passages that write different mips or different areas of the same texture (HiZ, `mip0…mip7`), a tracker at the resource level serializes the texture. Conclusion: The tracker’s graininess documentation ("resource") says exactly that, but our frame on this trait I didn’t check.
- **Two lines are not needed**: the locking of encoders in one command buffer is already working. The second phase will only add explicit synchronization through the `MTLEvent`.

### Gaps
-  Apple document on the rules for overlapping render and compute encoders of one queue on Apple GPU this time was not found; I'm based on the project measurement.
- Whether Metal covers consecutive dispatch inside the serial encoder in the absence of dependencies – according to the documentation, there is no direct measurement in the project.

## 8. Texture and compression formats: depth for SSAO, `read` vs. `sample`, cache

### Takeaway
SSAO reads the full-resolution `Depth32F` (3456×1918 × 4 B ≈ 26,5 MB) at random points in the hemisphere with the closest filtration. In this case, the hit check quantizes the depth to 1/32768 (15 bit). So, a copy of the depth in half resolution (R32F) or 16-bit (R16Unorm for verification, R16F linear depth for distance) reduces the working set of texture cache in 2–8 times. This is the most likely path to SSAO price in the woods and interiors, where it is three times higher. Confirm the `Texture Cache Miss Limiter` counters and `Texture Cache Read Miss Rate`.

### Cited Findings
- `zBufferFormat`: the first is `Depth32F`, then `Depth24x8`, `Depth16` (`renderer.cpp:67–76`); SSAO gets `zbuffer` with `Sampler::nearest`, `aoFormat = R8` results in effect resolution, blur results in full effect resolution (`renderer.cpp:2461–2501`, `renderer.h:239`) — [code](../../../../Jivat/common/graphics/renderer.cpp)
- `readZ` — `depthBuf.sample(sampler, uv, level(0.0))`; hit-check — `floor(z*32768.0+0.5) < floor(at1.z*32768.0)`; distance `unproject(vec3(at1.xy, z))` (`ssao.comp:135–169`) — [code](../../../../Jivat/shader/ssao/ssao.comp)
- "RGBA32F will be slower than FP16 variants when sampling filtered values"; smaller formats reduce traffic and take up less cache — [dock, WWDC21 10153](https://developer.apple.com/videos/play/wwdc2021/10153/)
- L1 data - 8 KB per core, L2 M1 Pro — 256 KB  M1 Pro — 24 MB, cache string - 128 B — [RE, Turner](https://github.com/philipturner/metal-benchmarks)
- There are M1 counters `Texture Cache Read Miss Rate`, `Texture Cache Miss Limiter`, `Lossless Compressed Texture Samples %`, `Compression Ratio of Texture Memory Read` — [file Apple](file:///System/Library/Extensions/AGXMetalG13X.bundle/Contents/Resources/AGXMetalStatisticsExternalA14X-derived.js)
- SSAO in the woods and interiors three times more expensive than the market; cache misses hypothesis at close geometry and the recipe for depth meps (Scalable Ambient Obscurance) [report 2026-11-07](../../../../reports/engine/2026-11-07-shader-optimisation/README.md)

### Inferences
- **Copy of depth for SSAO.**
  -  R32F in half resolution - without loss of accuracy and 4 times smaller working set. R16Unorm — half as much, hitting is retained (16 bit ≥ 15 bit quantization), but `unproject` for distance weight will lose accuracy in the distance because the nonlinear depth at the far plane is compressed. Compromise – R16F linear depth of the species: relative accuracy of 1/2048 for distance, check hit lead linear depth with tolerance.
  - Chain of Mips (SAO): Long-range samples read a small mip, and the price ceases to depend on the radius in pixels.
  - Creating a copy is one cheap full-screen pass, and in half resolution it can be written by the blur of the previous frame.
- **`read` against `sample`.** `texture.read(ushort2)` eliminates the normalization of coordinates and the state of the sampler; these are a few sampling instructions, not a cache. Secondary: Do it with a copy of the depth, where the coordinates are still recalculated.
- **D16 vs. D32F for half copy.** If the copy is a color target (R16/R32F), the depth format is not important. Making a copy with a depth buffer (D16) only makes sense if it is needed as a depth attachment;  SSAO is not required.
- **Compression.** `gbufNormal` how R32U gets `ShaderAtomic` (`mttexture.cpp:44`) is an open question for the project, whether it affects compression.  `Lossless Compressed Texture Samples %` counter on lighting passes will answer it without documentation.

### Gaps
- Texture cache size and layout of texture tiles on G13 in open sources did not find.
- Whether the `Depth32F` attachment is losslessly compressed and free of charge when sampled from compute is not documented; counter-check.

## 9. M3 and newer (family 9): dynamic caching What changes players with new ones Mac

### Takeaway
On M3, M4 and later, registers, threadgroup and tile memory are allocated dynamically by actual use, not by peak shader. The static employment ceilings in 1 are not valid there: they are replaced by Occupancy Manager, which restricts employment so that data is not forced out of the data L1. Editing that cuts the delay chain and the number of instructions (barriers, iteration costs, working textures) will help everywhere. edits that only shorten registers or TG- Memory, it'll help mostly M1 and M2.

### Cited Findings
- To the family 9 SIMD- The group reserved "the maximum register usage at any point in the program"; family 9 "register memory is now dynamically allocated and deallocated over the lifetime of the shader", register file becomes cache; same for threadgroup and tile memory; "you, the developer, need to optimize occupancy a lot less often than in the past" — [dock, Tech Talk 111375](https://developer.apple.com/videos/play/tech-talks/111375/)
- The core of the 9 family executes FP16, FP32 and integers in parallel "Up to 2x ALU performance", but requires instructions from multiple SIMD groups; FP16 recommended "wherever possible" — [dock, Tech Talk 111375](https://developer.apple.com/videos/play/tech-talks/111375/)
- Occupancy Manager: "Shader cores can set a target on the maximum occupancy to balance thread utilization and cache thrashing"; diagnosis - `Occupancy Manager Target`, L1 eviction rate, L1 residency and bandwidth; profiler with cost on lines and heat cards - on the family 9 — [dock, Tech Talk 111374](https://developer.apple.com/videos/play/tech-talks/111374/)
- According to the project, the doubled rate of fp16 appeared in M5 (WWDC25) — [report 2026-11-05](../../../../reports/engine/2026-11-05-shader-compile/README.md), the original source this time did not recheck

### Inferences
-  M3+ SSAO with 3344 B TG and 36 temp will be employed as a matter of fact the 36 SIMD ceiling will disappear. If SSAO is cheaper, it won’t be from our memory edits.
-  M3+ is more important than L1: `hitV` (TG memory) and texture workset is divided by one cache. A smaller copy of the depth (8 section) should help here, too, for the same reason.
- Profil SSAO on M3+ with a reasonably built-in Xcode profiler with a line value: this is the only platform where Apple documents it. The prologue and the sampling path are visible line by line.

### Gaps
- The project does not have its own measurements on M3+; the percentage of players on M3+ is unknown.

## 10. Summary list of edits for SSAO and Pipeline - by expected benefit per unit of work

### Takeaway
First the tool (PSO statistics flag), then three edits of SSAO that hit the delay chain rather than the registers: voting SIMD instead of barriers, fewer iterations with the same 32 samples, reading a step forward within the limits ~44 temp. Then a working set of textures (copy of depth, mips) and overlapping single-threaded dispatch with top work. Translation to fp16 and manual MSL - at the end and only according to statistics.

### Cited Findings
- Registers, TG memory and SSAO instructions and variants – the 1 and [ section of ] measurement above  36 temp / 515 instructions read the 56 temp pack, without the 32 temp / 380, full 32 temp / 778 scan, voting SIMD 36 temp / 495
- 16 sample-in 32 they just took it off −0,25 / −1,4 / −1,5 ms from 3,1 / 5,1 / 5,5 ms tracing — [report 2026-11-07](../../../../reports/engine/2026-11-07-shader-optimisation/README.md). In `numIter = 8`, the number of iterations and barriers (3 per iteration) does not change: only the number of samples per step changes, 4 → 2 (`ssao.comp:25–27`) — [code](../../../../Jivat/shader/ssao/ssao.comp)
- The direction table (minus `sin`, `cos`, `sqrt`) gave nothing: 4,85 → 4,82 ms — [report 2026-11-07](../../../../reports/engine/2026-11-07-shader-optimisation/README.md)

### Inferences
Order and Expectations - My Conclusions. Each item is a separate version with A B B A, as in the project.

1. **The flag `JIVAT_PSO_STATS=1` in Tempest** (18 bit when creating PSO, journal: temp, uniform, spill, TG, instructions). Just debugging, private option. Closes fragmented shaders and checks each variant before measurement. Work is about an hour.
2. **SSAO: vote SIMD instead `isSolved` and `shMaxSteps`** (`subgroupMax`, `subgroupBallot`/`subgroupAny`).  26 barriers per group go away, SIMD groups go out independently, sky goes out immediately. The view changes only in adaptability (8×4 blocks instead of the adaptability 8×8). The most likely win among short edits.
3. **SSAO: 4 iteration by 8 samples instead of 8 by 4** same 32 sample. Twice fewer decision checks and barriers if 2 is not done;  2 is less than half the number of `resolveOcclusion` and votes. Adaptability is rougher: check how many samples are spent on average.
4. **SSAO: depth reading one sample ahead** (pipelineization deep 1). On the sample to keep temp ≤ ~44: with TG 3344 B, employment will not fall Do not repeat the "four pack" (56 temp) – this has already shown the regression.
5. **Copy of depth for SSAO**, then mips (SAO): half resolution R32F or 16 bit (partition 8). Aiming at the woods and interior. First, `Texture Cache Miss Limiter` and `Texture Cache Read Miss Rate` counters on SSAO separately.
6. **Exposure, Irradiance and independent LUT fogs - in separate encoders near the top work** (the maps of the shadows, VSM), as it has already worked with the SSAO. Unchanged in Tempest. Parallel dispatch with real barriers – only if it’s not enough.
7. **SSAO:  `hitV` cells from shared memory to registers** (25 cells 8 bit = 7 word selection by chain `select`/shifts instead of dynamic index).  TG read-write on every hit and almost all TG memory goes away. The price is +7 temp and ALU, which is not a bottleneck here. Experience with the test of the sample: temp ≤ 44 and 0 spilt.
8. **SSAO: normal `gbufNormal`** instead of 4 readings and ~80 instructions, only if the prologue appears in line price (M3) or variant. The view is changing, we need a couple of shots.
9. **Cycle tips in SPIRV-Cross for MSL** (`LoopControl` → `#pragma clang loop unroll(...)`): repairs the loss of `[[dont_unroll]]` in `fog.frag`; the benefit of the fog.
10. **fp16 and lowering registers** — shaders only, whose flag from 1 will show temp > 52 and which are in the frame by default (candidates - `light.frag`, `main.frag`, lighting samples).
11. **Kernels with stack spilt** (304  176)B: Check if they are working on Mac by default. If yes, remove dynamically indexed local arrays.

### Gaps
- No edits from the list are measured in the frame; the winnings in MS are not valued and may be zero. It is only proven that SSAO and blur are not currently limiting employment, and "bundle reading" raises registers to the threshold at which employment falls.
