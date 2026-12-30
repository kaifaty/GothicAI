# Animation pose codec comparison

## Result

**Keep the float32 JCA1 blocks and the shared clip cache.** Both candidates pass the memory and quality gates. Both exceed the CPU limit for full poses on every workload. This decision applies to decoding neighbours for the existing sampler. It does not evaluate changing interpolation, compressing only on disk or caching decoded hot frames. The shipping converter, runtime, mod format and cache version stay unchanged.

The measurement used the engine at `a3d788e1e`, GCC 15.2, RelWithDebInfo with LTO and a converted Gothic II base with fingerprint `5a3a54125bf0bc6a4dfa29c573ede3b885dce129fda9cd03e344c6fe25b558e8`. All 12,001 keys stayed resident. The four Linux contracts passed on the same sources, covering `gothic-animsample-contract`, `gothic-pose-contract`, `gothic-xsoma-pose-slab-contract` and `gothic-motionmatch-cache-contract`.

### Storage and retained memory

Payload bytes exclude the unchanged index and script. The compact column includes eight bytes of position parameters per quantized clip. ACL includes the library's per-block headers.

| Clip | JCA1 | Compact | ACL | Logic events |
|---|---:|---:|---:|---:|
| HUMANS-S_WALKL | 22,848 | 9,800 | 4,711 | 2 |
| HUMANS-S_RUNL | 19,040 | 8,168 | 4,374 | 2 |
| HUMANS-T_RUNTURNL | 14,700 | 6,308 | 2,242 | 2 |
| HUMANS_1HST1-S_1HATTACK | 105,840 | 45,368 | 23,659 | 19 |
| HUMANS_1HST1-T_1HATTACKL | 16,800 | 7,208 | 3,518 | 8 |
| HUMANS_1HST1-T_1HPARADE_0 | 11,340 | 4,868 | 3,158 | 1 |
| HUMANS-S_1HRUN | 15,120 | 6,488 | 2,220 | 0 |
| HUMANS-S_SIT | 11,900 | 5,108 | 1,926 | 0 |
| HUMANS-T_DANCE_01 | 116,900 | 50,108 | 24,195 | 0 |
| Project skin fixture | 1,540 | 1,540 | 339 | — |
| **Total** | **336,028** | **144,964** | **70,342** | **34** |

| Pose storage and codec-specific buffers, bytes | JCA1 | Compact | ACL |
|---|---:|---:|---:|
| Decoder context per player | 0 | 0 | 128 |
| Neighbour buffer per player | 0 | 0 | 3,808 |
| Peak and retained, one actor | 336,028 | 144,964 | 74,278 |
| Peak and retained, 32 actors | 336,028 | 144,964 | 196,294 |
| Savings at 32 actors | — | 56.9% | 41.6% |

All players reuse fixed buffers, so these live byte counts plateau after preparation. Compact decoding uses local values for one bone. ACL holds four neighbouring poses of up to 34 bones. With one scratch buffer per sampling thread and 32 contexts on one thread the ACL estimate would be 78,246 bytes. The table charges the implemented per-player buffers. It accounts for the bytes each reader needs separately, excluding the common output and blend buffers (952 bytes each per player), container overhead, stack temporaries, allocator padding and the other readers coexisting in the probe. These are resource sizes, not process RSS or the full animation subsystem peak. There is no GPU upload in this test.

Preparation from the nine already loaded native arrays took 99,918 ns for float expansion and 48,430 ns for a compact copy. The largest destination allocations were 116,900 and 50,100 bytes respectively. The authored clip stays float in these two cases. ACL encoding of all ten already expanded clips took 598,414,748 ns, peaking at 787,005 requested ACL allocator bytes including earlier outputs. These are single-run incremental costs for the indicated operations. They exclude parsing, disk I/O, hashing and publication. Only JCA1 was read from the cache. Its nine blocks contributed 334,488 bytes of pose reads. Candidate payload sizes describe what would be stored, without assuming matching filesystem or I/O savings.

### Sampling CPU

Thread nanoseconds per batch, p50 / p95 / p99. For 32 actors the percentiles describe the whole batch. A p95 of 10,009 ns gives a budget of 11,510 ns for the 32-actor sequential test.

| Actors | Work | JCA1 | Compact | ACL |
|---:|---|---:|---:|---:|
| 1 | Sequential | 400 / 541 / 682 | 871 / 1,082 / 1,242 | 1,232 / 1,854 / 2,104 |
| 1 | Random | 412 / 621 / 871 | 913 / 1,113 / 1,303 | 1,272 / 1,934 / 2,264 |
| 1 | Blend | 1,021 / 1,103 / 1,192 | 2,064 / 2,225 / 2,325 | 2,676 / 2,786 / 4,058 |
| 1 | One bone | 170 / 200 / 280 | 181 / 211 / 300 | 311 / 452 / 521 |
| 32 | Sequential | 8,786 / 10,009 / 20,569 | 22,642 / 26,610 / 38,893 | 34,425 / 46,147 / 55,023 |
| 32 | Random | 9,508 / 11,011 / 24,756 | 23,604 / 31,259 / 40,827 | 35,667 / 50,335 / 56,836 |
| 32 | Blend | 29,936 / 41,738 / 46,498 | 64,922 / 79,179 / 84,258 | 84,599 / 102,702 / 120,316 |
| 32 | One bone | 1,232 / 1,362 / 1,763 | 1,694 / 1,853 / 2,314 | 6,102 / 6,873 / 18,134 |

An initial standalone probe also exceeded the budget at 32 actors, with sequential p95 of 9,628 / 31,990 / 48,852 ns. The final run uses the engine's loop classification, including the combo window, sparse root correction and full event clock. It supersedes the pilot. Timing differences between builds are not attributed to those changes.

### Quality and clocks

Compact matched the reference exactly for every metric. ACL results follow. Distances are in centimetres and rotations in degrees.

| Metric | Samples | p50 | p95 | p99 | Maximum |
|---|---:|---:|---:|---:|---:|
| Position | 269,320 | .001719 | .005585 | .006817 | .012044 |
| Rotation | 269,320 | .001272 | .043450 | .045875 | .054079 |
| Feet | 19,790 | .001831 | .004399 | .005562 | .008025 |
| Hands | 20,180 | .003016 | .006043 | .007013 | .011798 |
| Blade tip | 10,536 | .004220 | .009762 | .014170 | .019827 |
| Loop position | 3,568 | .000289 | .002624 | .004578 | .006162 |
| Loop rotation | 3,568 | .000573 | .044060 | .045637 | .048852 |

All 34 event descriptors matched in count, order, time and payload fields. Root keys matched exactly and cumulative displacement error was zero over 640,303 time comparisons. The maximum position error occurred at the neck in the attack combo. The maximum blade error occurred during the parry. Private paired projections of walking and the left strike showed the same support change and arm trajectory at the sampled times. They are generated from the same frame dump without shipping any game content.

## Decision criteria fixed before measurement

The [predeclared criteria](https://github.com/kaifaty/GothicAI/issues/3302#issuecomment-8221547285) use the merged JCA1 path from #3335 as the control for #3302. The index, on-demand reads and reference sampling required from #3300 are available. Its follow-up on nondeterministic combat remains separate.

Compare the exact same resident keys from nine BIP01 clips and a project skin fixture. Use the original six unsigned 16-bit codes where present, preserving authored floats elsewhere. Compare ACL 2.1.0 at 0.01 cm precision, a 10 cm shell and the default compression level. Preserve every key time. Run the engine's linear and sparse cubic sampling over the same neighbours. No parameter sweep.

A candidate must pass all of these conditions.

- Reduce retained pose bytes by at least 25% including decoder-specific working sets for 32 concurrent actors. Exclude the unchanged archive index, common output poses and diagnostic allocations.
- Keep p95 thread CPU within 15% and p99 within 25% of float sampling on both a single actor and 32 actors for sequential access, random seeks and transitions. Interleave the three readers on one thread. Use a single-bone probe as a diagnostic. This is a conservative screening test on Linux. Only a dedicated run in 21.10 can establish frame-time impact.
- After hierarchy composition, keep maximum error below 0.1 degrees and 0.1 cm. Limit feet and hands to 0.05 cm and a 100 cm blade tip to 0.15 cm. Include wraparound, reverse and interpolated samples. Keep the logical root track and ordered event records with their frame times exact.
- Retain JCA1 if either resource or quality gates fail for both candidates. Do not ship a new codec, block version or runtime switch without a winning candidate.

## Reproduction

The [probe](probe.cpp) is an offline Linux target. No game target includes these files. Supply a locally converted base and its matching JCA1 archive. Use an isolated build with the engine's normal development dependencies and tools enabled. The two header-only dependencies live outside the tree. Resolve [ACL v2.1.0](https://github.com/nfrechette/acl/tree/414689d5cff4286a7898487a46dc5e48005d38da) and its [RTM submodule](https://github.com/nfrechette/rtm/tree/d7982f2b2524feeb322f424b29cf43df30b5d5b7). Both use the MIT license. Redistribution would require retaining their [ACL](https://github.com/nfrechette/acl/blob/v2.1.0/LICENSE) and [RTM](https://github.com/nfrechette/rtm/blob/d7982f2b2524feeb322f424b29cf43df30b5d5b7/LICENSE) notices. The [release matrix](https://github.com/nfrechette/acl/tree/v2.1.0#supported-platforms) includes Linux x64, Windows x64 and ARM64, and macOS x64 and ARM64. This probe uses GNU C++ and the Linux thread CPU clock. Only Linux x86-64 was exercised.

Set `headers` to a directory with `acl/includes` and `rtm/includes`, `build` to an absolute disposable build path, `cache` to the base cache and `id` to its fingerprint. From the repository root, pass the extra options below to the usual Linux configuration and build with the project wrapper. On shared hosts run inside a scheduled job.

```bash
source scripts/ryzen-build.sh
ryzen_cmake -S "$PWD/Jivat" -B "$build" -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo "${RYZEN_CMAKE_FLAGS[@]}" \
  -DJIVAT_BUILD_TOOLS=ON -DCODEC_HEADERS="$headers" \
  -DCMAKE_PROJECT_Jivat_INCLUDE="$PWD/reports/engine/2026-12-30-animation-codecs/probe.cmake"
ryzen_cmake --build "$build" --target pose-codec-probe
mkdir -p .bench-out/animation-codecs
cd .bench-out/animation-codecs
"$build/jivat/pose-codec-probe" "$cache/$id/content/models" "$cache/animations/$id.jca"
```

The program prints the clock comparisons, payload sizes, errors and CPU distributions. Keep `frames.tsv` private. It contains positions after hierarchy composition at 40 ms intervals for the walk and the side strike. To compare frames, group by clip, time and reader, and connect each node to its parent using a single orthographic projection for all three rows. The comparison sheets use horizontal coordinate `0.55 x + 0.84 z` for the walk and `0.945 x − 0.327 z` for the strike, with vertical coordinate `y` and equal scale throughout. The strike keys only the left leg through the calf. Compare the keyed joints only, without inferring the missing foot from a bind pose. This view isolates pose sampling before IK, skinning, camera movement and gameplay decisions.

## Method

The reference is the verified float32 block read by `ClipArchive`. The probe checks every sample against the native reader, then checks the original six codes per key against that independent reference. The native v1 writer puts the sample array at offset zero, followed by the track indices. The corpus rejects a mismatch of byte length, track order, parent availability or decoded value. The tenth clip uses the project's [test skin](../../../Jivat/tests/gltf_skin_test.cpp) with its mirrored socket, a cubic root translation, a rotating spine and constant tracks. These are authored fixture keys at 10 Hz. Arbitrary curves must be baked to a uniform grid before this experiment. Native float tracks stay float in the compact reader.

The [ACL adapter](aclprobe.h) conjugates rotations to the library convention, normalizes them, uses unit scale and the QVV transform metric, and converts rotations back on read. It disables loop optimization and trivial key stripping. It seeks exact neighbouring keys so that Jivat's `mix` and `AnimSample::mixWeighted` determine interpolation. Slow tracks can require four keys. Direct interpolation inside ACL would not reproduce that curve. The single-bone experiment asks for the middle track directly. The transition mixes walk and run 60/40 with a 125 ms offset, including rebinding the ACL context.

For the nine native sequences, compare the preloaded model against the unchanged index with no pose samples attached. `Animation` consumes the source script in both cases. `Sequence::logicEvents` supplies ordered descriptors, including combat windows. Compare absolute root keys and `Sequence::translateXZ` at each integer millisecond over 100 periods for loops and one duration for transitions. This tests the shared logical clock independently of pose quantization. It does not replay AI decisions or establish damage parity in #3300.

The [error calculation](quality.h) uses engine hierarchy multiplication. Remove logical XZ, retaining the sparse offset from `AnimSample::offLine`. Sample forward and backward every 5 ms including the wrap interval. Include 200 walk/run blends. Both swing and support contribute to the foot maximum, so it bounds the support error for the available tracks. The blade point is 100 cm along local negative X at the right socket, or the wrist when the socket has no track. The seam metric compares both poses at the same time across the wrap interval.

For each workload rotate the order of the three variants, warm up for 300 batches and record 6,000 batches using `CLOCK_THREAD_CPUTIME_ID`. A batch covers one or 32 actors on one thread. Sequential samples advance by 16 ms and switch clip every 60 steps. Seed 3302 drives random clips and seeks. Samples include interpolation and output writes. FK, file reads and diagnostics are outside the timed interval. Clock overhead is included. This is most significant for a single bone on one actor. The shared functional host can affect cache and frequency. These CPU observations cannot establish FPS or a release performance claim.
