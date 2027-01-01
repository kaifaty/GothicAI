# Prepared resource acceptance

[Stage 21.10](https://github.com/kaifaty/GothicAI/issues/3309) tests the default loader separately from optional experiments.

See the [final Windows comparison](#windows-verification-after-the-bow-fix) and [release decision](#release-status). The first series below records the earlier build separately.

## Protocol recorded before running

Use revision `8481f910b73884ebe7978cc5a8ea285d1a9516cb` and the same executable for both profiles. Keep the same locally converted Gothic II expansion, empty overlay order, static GPA1, prepared world files, shader settings and automatic simulation. Use separate cache roots. A uses the pre-epic catalog readers with no animation or skin archive. B includes JCA1 and JSA2 with JMP1. Keep experimental pipeline warmup off in both. This isolates the runtime archive changes. It cannot attribute gains to earlier compiler, material or streaming changes shared by the two profiles.

Linux acceptance covers an isolated island, the SDK installation and updates, and paired NEWWORLD recordings of normal walking, weapon use, a spoken line, a portal and return, plus material and shadow views. Require equal action and contact events, matching animation phases, feet and weapon anchors within 1 cm, speech within one 30 Hz frame, no missing textures or new silhouette defects. Inspect matching frames. Record unmatched states separately. Allow six build/check cycles, fourteen game starts including reserve and one hour of queue waits. The approved extension adds the prepared half of the interaction pair and three SDK launches using the final build (four starts total).

Use a separate Windows benchmark build before one exclusive session. Use the same 2560×1440 window, settings and seed 73030 on the market walk, harbour, forest and return in `streaming-physics-khorinis`. Run AB then BA. Each arm starts with an empty application pipeline cache then immediately repeats with its own warm cache. Retain OS file caches and driver caches. Measure preparation separately on empty and populated derivative directories. Allow four spare launches for interference on top of eight planned starts and two hours of queue waits. After three cancelled reservations without gameplay, the waiting allowance was extended by two hours.

Check idle CPU and GPU before measurement. Reject competing builds, games and measurements with sustained background CPU above 10%. Report individual results and spread by cache state. Require no data or quality regression, no repeated rise over 5% in time to control or frame p95/p99 and no repeated peak memory increase over 64 MiB. Treat overlapping noisy results as inconclusive. Keep first-use and return spikes visible. Do not equate committed bytes with residency or sum overlapping owners.

## How it works now

The converter prepares [worlds and resource archives](../../../docs/asset-migration-converter.md#reading-importing-and-preparing-caches). The runtime looks for compatible files in the selected base cache. No experimental switch is needed. A project can ship [prepared packages](../../../docs/modding.md#prepared-game-and-mod-packages) without shipping authoring models.

With `JIVAT_LOADPROBE=1`, search the game log for `[loadprobe-ready]`. The NPC timestamps use the existing monotonic load clock. `npc_body` records the first nonempty NPC body after rig binding. `npc_pose` records the first update that reports `changed` with an NPC body. This includes empty layer updates, a retained pose during a sample retry and deferred skeleton work. It cannot certify the first fully sampled pose. The follow-up marker `npc_sampled_pose` records a completed NPC batch with sampled layers on a base skeleton. Pending or failed layers, retargeted render rigs and sidecar animation cannot qualify. The separate JCA1 `first_pose_ns` measures first request to first cache entry. Each marker fires once per process. They can describe different actors. Check the first rendered frame and the character captures separately. Leave the probe unset during ordinary play.

## Resource decisions

| Data | Runtime path and scope | Evidence and remaining boundary |
|---|---|---|
| World and static geometry | Keep prepared cells, GPA1 and the 36-byte vertex | [28-byte experiment](../2026-12-30-static-vertices/README.md) stayed offline. Both profiles use identical static inputs. |
| Animation | Keep float32 samples and shared JCA1 blocks in the prepared profile | [Compact and ACL decoders](../2026-12-30-animation-codecs/README.md) missed the CPU gate. Both remain offline. |
| Models and morphs | JSA2 contains JSR1 rigs, SKB1 skins and JMP1 morphs | The archive is a single deployment unit. This comparison cannot split its effects from JCA1. Retain source readers for catalog-only launches and loose overrides. |
| Materials | Keep logical names and resolve DDS from the winning layer | [Material study](../2026-12-30-material-inputs/README.md) and the overlay swap below. Baking a physical path would break overrides. |
| Shaders | Keep per-device disk caching. Prepare three lighting variants in the background on Vulkan. | [#3399 follow-up](../2026-12-31-pipeline-warmup/README.md) covers the cold flight pause observed below. Other pipelines remain lazy. |
| SDK games and mods | Use JSK1 and DDS for the declared distribution profile | Keep ordinary SDK packages for inputs outside its [limits](../../../docs/modding.md#prepared-game-and-mod-packages). |

## Installation

The Linux game check started from a local native Night of the Raven catalog (`c946f567302f`, file manifest SHA-256 prefix `a9b8c2614d37`) in a fresh cache. The first resolve prepared four worlds, 3,977 clips, 260 rigs, 316 skins, 61 morphs and 1,351 static meshes. A second resolve reused the generation with no conversion jobs. This exercises a clean derivative install. Original archive import is a separate step.

The rebuilt standalone island completed its 900-frame route with four crossings, 14 loads, five unloads, one jump and one landing. The trace covered 1,460 paths and found no forbidden access. Both island runs logged four unavailable sky layer names and an absent light preset index. The final trace includes successful opens of all four generic day and night DDS layers used by the [sky fallback](../../../Jivat/common/graphics/sky/sky.cpp). The [island view](../../../Jivat/island/program/islandview.cpp) supplies its lights directly. No unknown light preset or missing texture diagnostic followed.

The three SDK scenes passed again after relinking with the final renderer. The check installed three packages into an empty directory with a private home and engine core. With both mods installed, the scene selected BLUE and 46 frames. Updating the order to put mod A last selected RED and 31 frames. A truncated JSK1 failed digest verification and left the active game pointer unchanged. Disabling both overlays then loaded CLOTH and 16 frames. Each scene checked the Luau player and a 4×4 DXT1 texture. File tracing found no source GLB or converter opens.

### Package updates and installation on a converted game (#3298)

The [resource compiler contract](../../../Jivat/tools/prepare/resourcecooktest.cpp) interrupts publication after reading a staged block and checks that the active manifest and data survive. The installation checks above cover reuse and reversal of overrides. The following Linux checks exercise the package reader and the installed game.

- Install the prepared `sample_game` in an empty directory. In separate updates, mark the 16-frame clip as a synthesized idle or change its only track to node 1 on a one-node skeleton. Recompute the block and package digests. The old reader accepted the invalid idle in the [package test](../../../scripts/tests/test_gothic_mod.py). The corrected Mod Kit and launcher rejected both updates before activation. The active generation stayed unchanged and the prepared scene still loaded HERO.GLB, the Luau probe, 16 S_RUN frames and the 4×4 DXT1 CLOTH texture.
- Pack, verify and install the ordinary [Ember Smithing](../../../mods/examples/ember_smithing) overlay into an empty mod directory alongside the previously converted local catalog above. Run [modkit-crafting-ui](../../../scripts/bench/modkit-crafting-ui.bench) in NEWWORLD. The Linux Vulkan run loaded the base and overlay, initialized the static and skin caches and drew the preview 15 times at the first check. Two crafts consumed four blanks and produced two blades. The scenario reached `done` before a log excerpt command hit a closed pipe. The queue and game logs identify the Linux run despite the local bench wrapper writing `mac` in its host file.

The package checks cover clip metadata. Mesh, rig and sample decoding still require [runtime validation](../../../Jivat/common/graphics/mesh/cookedglb.cpp). The converted catalog stayed local and outside the mod package.

## Linux gameplay

Use NEWWORLD at noon, seed 73013, 800×600 Vulkan offscreen with 48 kHz loopback. Compare by segment and simulation frame at 30 Hz. No overlay packages were active. The Linux profiles logged the static cache and both NPC timestamps. Only B opened JCA1 and logged prepared skin and morph reads. On the view route B read 82 clips (1,674,708 bytes, 490,468 ns to the first ready cache entry) with zero decode failures or budget misses.

| Check | Paired observation |
|---|---|
| Walk at the market | Hold forward for 3 s in walk mode toward `NW_CITY_MERCHANT_PATH_09`. All 162 rows agreed on body state, layers, root, contact weights and both post-IK ankle and toe positions. Maximum displacement was 415.83 cm. Each foot crossed the 0.5 support threshold six times. The side views showed matching weight shifts and stops. |
| Portal from the farm to the tower valley and back | All four checks passed on each side. The same entity lost its body and proximity registration in transit and regained both at the destination and on return. First captures after the readiness checks showed the hero on the ground. RGB mean absolute error was below 0.001 at the destination and 0.681 on return on a 0–255 scale. |
| Recorded Xardas line | `DIA_Addon_Xardas_Hello_14_00` had 263 active speech frames out of 441 on each side. Line clocks, voice inputs, mouth opening and blink weights matched. Audio envelope lag between profiles was zero frames. Both had the same one-frame offset between audio and mouth. |
| Materials, shadows and first character view | At the market, harbour, forest and market revisit, respectively 51, 1,566, 0 and 99 of 480,000 pixels differed. Per-view RGB p99 error was zero. Two pixels differed by more than eight levels on return. Side-by-side inspection found no new missing materials, shadow gaps or silhouette changes. The first Xardas close-up had RGB p99 error 1. |

The views and movement logs each contained the same 23 unresolved texture names on both sides, including alternate armor and body textures. All 23 are in the [original source inventory](../../../docs/asset-migration.md) of requests absent from the archives and loose files. B added no missing names. Neither profile is warning-free.

An initial transfer rehearsal timed out waiting for texture demotions with deterministic settling enabled. Another run yielded the GPU to the island. Exclude both. For the completed route, let the walk finish before repositioning, turn off deterministic settling during the live portal and restore it for the face capture.

### Interaction check

Hostile rats interrupted the tower conversation. In the separate spoken-line pair they hit the player seven times in A and twelve times in B. The hero's roots diverged by up to 121.30 cm during that segment. The subsequent bow sequence had equal root positions and release frames 67 and 153, but the hand differed by 2.99 cm at frame 5. Both shots struck the environment. This exceeds the 1 cm limit. These runs support the facial comparison only for the matched voice inputs. They cannot establish combat or interactive dialogue parity.

The isolated pair cleared nearby opponents in the test session and selected the first of three dialogue choices. All 630 Xardas frames agreed on root, body state, layer count, feet, hand, speech timing, mouth opening and blink. Both recorded 267 active speech frames. Paired close-ups showed the same expressions.

In the 196-frame bow sequence both shots hit the same target, first a limb at 968 cm and then the torso at 962 cm. The root, draw, nock, hold and span agreed. The right hand differed by 0.014 and 0.020 cm at releases 67 and 153. The largest distance was **2.90 cm at frame 5**. Frames 3–6 exceeded 1 cm. Post-IK ankles differed by up to 1.36 cm on the left and 1.48 cm on the right. Right-foot support weights differed on frames 2–6 without changing any 0.5 threshold crossing. Paired side views show the same action and stance but the positional check fails.

The early deviation also appears in the interrupted pair. Neither pair isolates the cause. Compare identical-profile repeats and trace the layer sample times and pre-IK transforms over frames 2–7 before attributing it to a decoder.

### Combat parity

[Follow-up #3413](https://github.com/kaifaty/GothicAI/issues/3413) used the same A and B profiles on Linux. Start from `1c0299dfa6c6`. Use the first segment of [bow-draw](../../../scripts/bench/bow-draw.bench), seed 73013, deterministic 30 Hz, `view clean 30`, overlay off. Replace the tower and turn with `goto NW_BIGFARM_VORPOSTEN1_01_RIGHTFIELD_02` and `face 90`. After the 500 ms wait, clear 3000 cm. Record through `novice_side` only. Put `mark stream_warm_5s` immediately before recording and after stopping for two extra memory snapshots.

The control pair used the previous weapon requests with temporary logging of unavailable bow samples. Both runs started `T_BOWRUN_2_BOWAIM` at 2701 ms. B lacked its samples at that point. The right hand differed by 2.8972 cm at frame 5 and the right ankle already differed by 1.4776 cm before IK at frame 4. The trace also caught an earlier draw transition outside the recording. The fix requests the aim transitions when drawing or equipping a ranged weapon. It does not wait for a read or change the animation clock.

| Check after the change | Observation |
|---|---|
| Two shots | All 196 frames in both profiles agreed with the original A recording on root, body state, layer count, bow metrics, right hand, foot support, ankles before and after IK and final toes at recorded precision. Maximum logged hand and support displacement between profiles was 0 cm. The paired side views matched on frames 2–7 and both releases. |
| Combat events | Releases and shot sounds at frames 67 and 153, limb and torso hits at 73 and 159 (968 and 962 cm), reload sounds at 76 and 162. Net damage events were 18 and 30 with an immortal target. No duplicates. |
| [Fixed parries](../../../scripts/bench/melee-parry-fixed.bench) | All 274 frames agreed on the same position and support measures. In both traces, contact at frame 6 produced one damage event (net 4 with god mode). Variants 2, 0, 1 blocked contacts at 69, 143, 217 with 33, 33, 100 ms of defence elapsed. Each cost 5 stamina and emitted one `D_PARADE`. No fallback draws. Paired views agreed through each block. This holds actions fixed and leaves autonomous AI testing separate. |
| [Stamina](../../../scripts/bench/melee-stamina.bench) in B | The hero reached zero on the fifth jump back and recovered enough to attack. At zero stamina the bandit refused the fighting jump back and accepted the unarmed step. |

The same executable ran both final profiles. The pose, animation lookup, pose storage and skeleton lookup contracts passed. The crossbow transition has synthetic coverage only. Asynchronous hints can still miss on immediate input or under pressure.

In the final bow pair, `npc_pose` and `npc_sampled_pose` fired at 4249.60 and 5329.77 ms in A, 4056.43 and 4564.74 ms in B. These are milestones from a shared functional run. Use an exclusive host to compare timing. B opened the index in 8,437,173 ns with zero pose reads and reported 319,780 ns from the first request to the first ready entry.

| Bow run | Animation CPU bytes after load / before recording / after recording | Decoded blocks before / after recording |
|---|---|---|
| A, both builds | 58,943,421 / 58,943,421 / 58,943,421 | Direct catalog |
| B, control | 9,328,751 / 12,535,011 / 12,964,987 | 291 / 318 |
| B, fixed | 9,328,751 / 12,567,823 / 12,964,987 | 295 / 318 |

Both B runs ended the segment at 5,299,616 decoded bytes, also the sample high-water mark, within 8 MiB. No budget misses or decode failures. The CPU snapshots include other animation storage. They cannot establish its continuous peak or memory after unloading.

### Animation memory

[Issue #3300](https://github.com/kaifaty/GothicAI/issues/3300) needs an identical action sequence and a high-water mark spanning load, play and teardown. The original [walk comparison](../../../scripts/bench/hero-walk-startstop.bench) in [#3335](https://github.com/kaifaty/GothicAI/pull/3335) matched 1,068 frame keys and 16 selected events. Later autonomous fights took different branches. Use the fixed parries and stamina check above for event parity and exhaustion respectively.

The [animation lookup contract](../../../Jivat/tests/animation_lookup_contract.cpp) covers a stalled reader, shared requests, cancellation, pinned samples, eviction and corrupt data. The [skeleton](../../../Jivat/tests/skeleton_lookup_contract.cpp) and [pose](../../../Jivat/tests/pose_contract.cpp) contracts exercise logical playback without sampling and delayed phase recovery. The [base content contract](../../../Jivat/tests/basecontent_contract.cpp) exercises overlay selection and removal. The new owner check follows a lease through reset and release.

For the Windows pair, use one executable and two fresh application caches with identical worlds, GPA1 and JSA2. Add JCA1 only in B. Keep OS and driver caches. Run [fixed parries](../../../scripts/bench/melee-parry-fixed.bench) at 30 Hz in NEWWORLD with seed 73013, 800×600 Vulkan, isolated animation RNG and body tracing. Insert a world check and use the same two memory markers as for the bow. Require equal contact frames, parry choices, damage, stamina and sounds. Compare root and layer state exactly and hand, ankle and toe positions within 1 cm.

The first pair used the default moving physics window. After the initial move to the farm, A logged five window stalls and B four. The simulation steps differed before recording. The 167 ms wait put the first block on frame 69 in A and 68 in B. Contact at 69 hit in A and was blocked in B. Both emitted three parry sounds. Exclude these 275 vs 274 frames from the identical-input comparison. A peaked at 58,426,200 animation bytes and B at 12,747,973.

For the matched pair, use `JIVAT_NPC_SIM_TIER=full` in both profiles to keep terrain resident. On Windows with an RTX 3080, base `2331d381d5d5` and executable SHA-256 prefix `1852245a0a88`, both processes exited successfully under one exclusive reservation. The recorded positions agreed exactly on all 274 frames. Paired views at each block and five frames later showed matching motion. Contacts, branch choices, seven stamina charges, damage and sounds matched the Linux fixed trace above.

| Load probe | A, direct | B, JCA1 |
|---|---:|---:|
| Libraries / unique requests | 45 / 3,488 | 45 / 3,488 |
| Library load time / attributed bytes | 740.958 ms / 43,402,804 | 38.457 ms / 3,531,896 |
| Index open / index bytes / pose reads at open | — | 13.639 ms / 1,773,064 / 0 |
| First request to ready block | — | 85.7 µs |
| First sampled NPC from load clock | 29,686.986 ms | 28,532.590 ms |
| Reads / decodes / sample bytes after combat | — | 348 / 348 / 6,114,920 |
| Worker read and decode time | — | 37.539 ms |
| Acquire lock wait, total / longest | — | 1.266 ms / 73.5 µs |
| Animation bytes after loading | 58,426,200 | 8,902,989 |
| Animation bytes before / after combat | 58,426,200 / 58,426,200 | 12,826,205 / 13,355,969 |
| Peak animation bytes | 58,426,200 | 13,355,969 |
| Animation bytes before resource destruction | 58,426,200 | 7,224,345 |

Keep JCA1. Its decoded poses peaked at 6,114,920 bytes within the 8 MiB budget and fell to zero before resource destruction. No failed reads, pending requests at exit or budget misses. The remaining storage includes the libraries and archive index. The earlier Linux combat comparison in #3335 measured 58,874,734 vs 9,328,751 bytes after loading with the same 82 prepared blocks (1,674,708 sample bytes) as the current Windows load. Compare within each pair because layouts and builds differ.

#### Limitations

[Default window timing](https://github.com/kaifaty/GothicAI/issues/3435) remains open. A single matched pair isolates pose storage under full simulation. It cannot establish a typical startup speedup or event parity at different simulation steps. The [owner estimate](../../../docs/asset-migration-converter.md#animation-pose-archives) excludes transient buffers and allocator overhead. Library bytes describe memory, not physical disk reads. The direct path has no sample worker or acquisition lock.

## Windows performance

The profiled game and both converters built successfully. For the control converter only, omit the calls `ClipCook::prepare(base,key,false)` and `SkinCook::prepare(base,key,false)` in `ContentPrepare::prepareResolved`. The two profiles share the game executable, including the two timestamp probes added here.

### Preparation

The native catalog (`2331d381d5d5`, file manifest SHA-256 prefix `fb1cc3abb8aa`) occupied 4,368,025,175 bytes. Both copies produced byte-identical world files (264,722,378 bytes) and GPA1 (21,734,158 bytes). B added 66,379,564 bytes of JCA1 and 26,302,160 bytes of JSA2, **88.39 MiB** combined. The local compiler cache grew separately from 14,316,195 to 95,974,134 bytes. Exclude it from distribution.

| Input | A first / repeat (s) | B first / repeat (s) |
|---|---:|---:|
| Existing native catalog, empty derivative directories | 42.936 / 2.410 | 63.004 / 2.444 |
| Original Gothic II expansion, empty base and derivative directories | 1007.186 / 2.541 | 1003.873 / 2.506 |

The full imports excluded video conversion. Both produced the same catalog fingerprint and manifest digest as the two gameplay profiles. A first attempt inherited the explicit gameplay base and failed the empty-cache path check. Only the subsequent fresh imports count here. Each preparation comparison ran once in A then B order in a separate exclusive reservation from gameplay. The three-second difference on a roughly 1,000-second import is inconclusive.

### Matched runs

All seven retained measurements came from one exclusive reservation with executable SHA-256 prefix `93f0360f3918`. Use a private user profile and empty content directory. Check for the static cache, the expected animation reader, a successful streaming world check, ten player snapshots, a completed flight, no failed events or profile overflows and a normal process exit. The ten root positions stayed within 7.72 cm of their respective first-run samples under real-time input. Use the fixed-step Linux runs for pose comparisons.

Twelve game starts in total. The first saw an existing world edit, used resident physics and failed the streaming check despite exiting normally. Exclude that run. Before every measured start require twelve consecutive three-second intervals below 10% CPU and 20% GPU with median CPU below 5%. Reject other builds or games, median external CPU of at least 5% or two adjacent samples above 10% during gameplay. Exclude one B cold run for sustained load and three warm runs (B twice, A once) for medians of 5.609%, 5.069% and 5.103%. Retained runs had median background CPU of 4.12–4.87%, with isolated samples up to 12.25%. Pair 2 has no eligible warm control. No extra starts were made.

The first column of timings measures process launch to the streaming world check, sampled about every 50 ms. This approximates time to control. Frame, body and change use the internal clock described above. All times in ms. PSO reports total and largest creation call across 104 lazy graphics pipeline creations per run. These count runtime creations, including those backed by a driver cache. They do not measure driver cache misses.

| Pair and cache | World | First frame | Body | Change | PSO sum / max |
|---|---:|---:|---:|---:|---:|
| 1A cold | 31113 | 28807 | 27114.08 | 27114.20 | 24425 / 879 |
| 1B cold | 29973 | 27685 | 26808.49 | 26808.63 | 24358 / 887 |
| 2B cold | 29980 | 27686 | 26822.65 | 26822.76 | 24643 / 917 |
| 2A cold | 31045 | 28789 | 27140.41 | 27140.52 | 25111 / 955 |
| 1A warm | 8196 | 5870 | 3819.34 | 3819.46 | 852 / 27 |
| 1B warm | 6952 | 4673 | 3606.34 | 3606.48 | 911 / 33 |
| 2B warm | 6839 | 4541 | 3518.84 | 3518.97 | 918 / 32 |

B reached the world check 1.140 and 1.065 s earlier cold, 1.244 s earlier in the single warm pair. Variation in pipeline creation time limits attribution. Warm starts loaded the application pipeline file. Cold starts logged an empty cache.

### Frame cost

Consecutive frame starts in each sample, in ms. Columns show p50 / p95 / p99 / maximum. Publication is the largest per-frame sum of `bucket_publish_ns` for each section.

| Pair and cache | On foot | Flight | Publication on foot / flight |
|---|---|---|---|
| 1A cold | 8.82 / 10.24 / 10.69 / 46.35 | 9.03 / 10.88 / 14.42 / 1204.71 | 0.192 / 0.264 |
| 1B cold | 8.79 / 10.18 / 10.56 / 13.20 | 8.99 / 10.84 / 13.79 / 1171.53 | 0.188 / 0.197 |
| 2B cold | 8.84 / 10.30 / 10.71 / 13.48 | 9.07 / 10.75 / 13.69 / 1204.50 | 0.206 / 0.252 |
| 2A cold | 8.81 / 10.23 / 10.58 / 14.16 | 9.00 / 10.84 / 13.77 / 1301.01 | 0.248 / 0.273 |
| 1A warm | 8.81 / 10.23 / 10.61 / 13.60 | 8.98 / 10.95 / 13.96 / 42.18 | 0.248 / 0.206 |
| 1B warm | 8.79 / 10.24 / 10.74 / 13.43 | 9.01 / 11.01 / 13.88 / 20.17 | 0.197 / 0.225 |
| 2B warm | 8.77 / 10.20 / 10.55 / 14.38 | 9.03 / 10.79 / 13.72 / 19.27 | 0.209 / 0.285 |

No repeated p95 or p99 regression above 5%. The distributions overlap. Neither path meets the 8.33 ms frame target. Cold flights still stall for over one second. In order 1A, 1B, 2B, 2A, [waiting for command recording](../../../Jivat/common/mainwindow.cpp) took 1196, 1162, 1195 and 1292 ms on the worst cold flight frames. The 46 ms walk and 42 ms warm flight outliers in 1A instead included 39 and 36 ms of parallel animation work. The association of long recording waits with an empty pipeline cache warrants [#3399](https://github.com/kaifaty/GothicAI/issues/3399). Pipeline totals alone cannot identify the cause of an individual frame.

### Memory and reads

All sizes in MiB. Reads are the process I/O counter, including cached reads. Device is the highest engine GPU byte counter at a load probe. Peaks show Windows peak working set and sampled maxima of private bytes and local video usage (D3DKMT). Departure and return show median working set / private / local video over one second ending at each route marker. These measures overlap. The local usage counter cannot identify which resources were physically resident.

| Pair and cache | Reads | Device | Peaks | Departure | Return |
|---|---:|---:|---|---|---|
| 1A cold | 3119 | 1493 | 1425 / 3328 / 1832 | 1308 / 3172 / 1792 | 1311 / 3201 / 1819 |
| 1B cold | 3111 | 1493 | 1342 / 3254 / 1836 | 1227 / 3100 / 1793 | 1285 / 3185 / 1819 |
| 2B cold | 3126 | 1493 | 1342 / 3252 / 1829 | 1222 / 3100 / 1794 | 1268 / 3164 / 1816 |
| 2A cold | 3134 | 1492 | 1430 / 3341 / 1831 | 1293 / 3165 / 1790 | 1332 / 3232 / 1819 |
| 1A warm | 2837 | 1617 | 1319 / 3277 / 1856 | 1196 / 3111 / 1815 | 1305 / 3247 / 1842 |
| 1B warm | 2799 | 1616 | 1290 / 3243 / 1855 | 1132 / 3044 / 1814 | 1272 / 3211 / 1843 |
| 2B warm | 2831 | 1616 | 1317 / 3266 / 1860 | 1143 / 3049 / 1816 | 1296 / 3235 / 1846 |

B reduced peak working set by 82.3 and 88.0 MiB cold, 29.6 MiB in the warm pair. Local video peaks differed by less than 4 MiB within pairs. Both retained more memory on return than at departure. A single return cannot establish reuse on later visits or rule out a leak.

At the `session_end` load marker, animation CPU storage went from 55.72 to 8.49 MiB. Model, NPC model and skeleton counters held at 9.04, 6.70 and 0.77 MiB. World source storage varied between 1.71 and 4.46 MiB. All 663–666 logged static pack lookups per run were hits. B reported 1,674,708 bytes of cached clips and 0.086–0.374 ms to the first ready entry.

## Windows verification after the bow fix

**Decision for [#3309](https://github.com/kaifaty/GothicAI/issues/3309)** — retain the default prepared archives for converted games. B reached the streaming world check **1.55–2.58 s earlier cold** and **1.11–1.41 s earlier warm**. Its peak working set fell in all four pairs. Frame times overlap. The long pause on the first cold flight still occurs with either reader.

### Matched profiles

Build `4c89033f58f72c9f31f42d302ec7d2fe220f9f45` once with profiling, RelWithDebInfo and Vulkan. All measurements below used executable SHA-256 prefix `85259dd4d6bf`. The catalog and both manifest digests matched the [previous installation](#preparation). Resolving the catalog with this build reproduced the same byte counts for world files, GPA1, JCA1 and JSA2. The import times above belong to the earlier build.

Use the same catalog, world files and GPA1 for A and B. Add only JCA1 and JSA2 for B. Keep a private user profile, empty content directory, no overlay mods and no explicit pipeline warmup. Run [streaming-physics-khorinis](../../../scripts/bench/streaming-physics-khorinis.bench) at 2560×1440 with seed 73030. Insert `mark stream_warm_5s` after the market and return markers. After the last 2.2 s wait, repeat the same 20 m/s flight and return, including the 10 s wait and streaming barrier. Use a distinct profile segment and return marker for the repeat. Preserve the OS and driver caches. Each cold start logged an empty application pipeline cache. Its warm partner loaded that file in a new process.

The approved budget was eight starts plus four replacements and up to two hours of queue time. One exclusive reservation sufficed. Of ten starts, we excluded the original cold 2B for sustained background load (31.53% peak) and cold 2A for sustained load and a 6.76% median. Both replacements started with empty application caches. All eight accepted runs passed the [idle and background filters](#matched-runs), streaming world check, ten player snapshots, two 634.61 m flights, frame profile checks and normal exit. The largest distance from the corresponding first-run root sample was 7.52 cm with real-time directional input. The [fixed-step checks](#combat-parity) establish pose parity for the tested Linux scenes.

### Startup

Times in ms. World is the external launch-to-world-check proxy for control. Frame and NPC milestones use the internal clock. The NPC columns give body binding, first reported change and first sampled base skeleton. PSO gives total and maximum creation time. Background is median CPU outside the game.

| Run | World | First frame | NPC body / change / sampled | PSO sum / max | Background % |
|---|---:|---:|---|---|---:|
| 1A cold | 32267 | 29768 | 27093.6 / 27093.8 / 29165.3 | 23876.6 / 848.3 | 2.614 |
| 1B cold | 29688 | 27467 | 26642.1 / 26642.2 / 26948.6 | 24060.2 / 871.0 | 3.156 |
| 2B cold | 29810 | 27513 | 26678.8 / 26678.9 / 26989.1 | 23916.5 / 855.0 | 3.067 |
| 2A cold | 31364 | 29111 | 27374.1 / 27374.2 / 28529.3 | 24655.0 / 911.4 | 4.43 |
| 1A warm | 7931 | 5698 | 3769.0 / 3769.1 / 5053.4 | 813.9 / 24.1 | 2.923 |
| 1B warm | 6819 | 4535 | 3516.5 / 3516.6 / 3926.2 | 835.3 / 31.2 | 3.096 |
| 2B warm | 6756 | 4496 | 3475.6 / 3475.8 / 3881.0 | 863.7 / 28.4 | 3.453 |
| 2A warm | 8162 | 5862 | 3835.5 / 3835.6 / 5160.5 | 880.8 / 31.1 | 4.577 |

The first sampled skeleton arrived 2.22 and 1.54 s earlier in B cold, 1.13 and 1.28 s earlier warm. The first ready JCA1 entry took 0.084–0.132 ms from request. The two measurements use different starting points. Both cold and warm starts retained the direction of the earlier startup gain. With two pairs per cache state, the exact magnitude remains uncertain.

### Route timing

Frame intervals in ms, p50 / p95 / p99 / maximum. Publication is the maximum per-frame sum of `bucket_publish_ns` for walking, first flight and second flight respectively.

| Run | On foot | First flight | Second flight | Publication |
|---|---|---|---|---|
| 1A cold | 8.81 / 10.20 / 10.65 / 47.39 | 9.07 / 10.98 / 14.42 / 1184.84 | 8.97 / 10.69 / 13.51 / 42.62 | 0.240 / 0.211 / 0.060 |
| 1B cold | 8.78 / 10.15 / 10.58 / 13.47 | 9.01 / 10.80 / 13.68 / 1168.91 | 9.10 / 10.93 / 13.83 / 17.19 | 0.164 / 0.218 / 0.068 |
| 2B cold | 8.80 / 10.23 / 10.63 / 14.28 | 9.03 / 10.92 / 13.73 / 1153.68 | 9.05 / 10.87 / 13.86 / 22.98 | 0.232 / 0.231 / 0.080 |
| 2A cold | 8.82 / 10.20 / 10.63 / 14.45 | 9.03 / 10.93 / 13.97 / 1211.50 | 9.09 / 10.87 / 13.84 / 17.74 | 0.214 / 0.202 / 0.064 |
| 1A warm | 8.83 / 10.24 / 10.63 / 13.49 | 9.02 / 10.80 / 13.96 / 24.81 | 9.06 / 10.89 / 13.84 / 17.52 | 0.236 / 0.191 / 0.068 |
| 1B warm | 8.84 / 10.26 / 10.65 / 13.71 | 9.04 / 10.92 / 14.00 / 19.92 | 9.04 / 10.89 / 13.80 / 17.52 | 0.340 / 0.224 / 0.061 |
| 2B warm | 8.82 / 10.25 / 10.68 / 13.49 | 9.12 / 11.11 / 13.95 / 19.16 | 9.04 / 10.86 / 13.81 / 16.98 | 0.190 / 0.207 / 0.060 |
| 2A warm | 8.82 / 10.24 / 10.64 / 13.74 | 9.09 / 11.00 / 13.91 / 17.65 | 8.99 / 10.89 / 13.66 / 17.30 | 0.196 / 0.185 / 0.065 |

The largest paired increase across all p95 and p99 comparisons was 2.36%, within the 5% limit. Neither profile consistently meets the 8.33 ms frame target. On each cold start, the longest frame of the first flight spent, in table order, 1174, 1161, 1144 and 1201 ms waiting for command recording (`record_join_ns`). Run 1A cold also spent 39 and 36 ms in `finish_step_ns` on its worst walking and repeat frames.

Each run logged 73 material pipeline cache misses and 104 draw-time pipeline builds. The cumulative pipeline count was 101 before flight, 104 on first return and 104 on second return. These are in-process creation events. A driver cache hit can still require a creation call. The same builds on warm starts cost far less. The traces do not identify a single pipeline responsible for the wait. Keep explicit warmup out of the default profile pending [#3399](https://github.com/kaifaty/GothicAI/issues/3399).

### Memory and reuse

All sizes in MiB. Reads include cached process I/O. Device is the maximum sampled engine GPU allocation counter. Triples show working set / private bytes / D3DKMT local video usage. Peaks use the Windows working set high-water mark and sampled maxima for the other two. Market and returns use the preceding one-second median at the same market location. The counters overlap and local usage does not establish per-resource residency.

| Run | Reads | Device | Peaks | Market before flight | First return | Second return |
|---|---:|---:|---|---|---|---|
| 1A cold | 4330 | 1620 | 1409.8 / 3312.8 / 1833.7 | 1332.5 / 3200.7 / 1795.6 | 1355.8 / 3249.2 / 1821.2 | 1407.3 / 3298.9 / 1818.1 |
| 1B cold | 4297 | 1620 | 1335.8 / 3248.0 / 1832.9 | 1257.0 / 3133.7 / 1794.6 | 1260.2 / 3159.7 / 1818.1 | 1317.1 / 3218.0 / 1818.6 |
| 2B cold | 4316 | 1622 | 1330.0 / 3244.1 / 1835.1 | 1252.2 / 3159.5 / 1821.0 | 1245.5 / 3145.2 / 1816.0 | 1321.6 / 3224.2 / 1818.5 |
| 2A cold | 4376 | 1620 | 1430.9 / 3333.2 / 1825.5 | 1367.5 / 3238.9 / 1790.6 | 1319.5 / 3204.3 / 1809.9 | 1392.8 / 3284.4 / 1812.5 |
| 1A warm | 4023 | 1622 | 1368.6 / 3313.7 / 1858.5 | 1280.0 / 3186.6 / 1815.3 | 1344.0 / 3281.2 / 1845.3 | 1360.3 / 3263.9 / 1813.8 |
| 1B warm | 3980 | 1620 | 1320.3 / 3252.3 / 1854.2 | 1225.9 / 3140.1 / 1816.1 | 1291.0 / 3230.3 / 1841.8 | 1316.5 / 3230.2 / 1814.2 |
| 2B warm | 3982 | 1619 | 1289.6 / 3234.7 / 1852.2 | 1215.3 / 3130.3 / 1814.1 | 1269.0 / 3206.3 / 1839.7 | 1278.6 / 3187.2 / 1811.5 |
| 2A warm | 4024 | 1621 | 1328.2 / 3279.3 / 1854.8 | 1231.9 / 3169.6 / 1838.8 | 1303.7 / 3247.5 / 1842.3 | 1232.0 / 3167.0 / 1843.9 |

B reduced peak working set by 74.00 and 100.84 MiB cold, 48.32 and 38.58 MiB warm. Peak private bytes fell by 44.65–89.13 MiB. The largest increase in local video peak was 9.56 MiB, below the 64 MiB limit. Unlike peak working set, working set at the second return did not improve in every pair.

- **Animation.** A held 55.72 MiB at every probe. B reported 8.49 MiB after loading, 12.50–12.54 before flight, 13.09–13.25 after the first return and 13.31–13.51 after the second. New block reads dropped from 40–45 to 10–19 on the second circuit. Sample storage peaked at 6.61 MiB or less within the 8 MiB budget. No decode failures, budget misses or evictions occurred at the probes.
- **Geometry.** All 805–810 static pack lookups per run hit. Each run reported 213 mesh reuses, 213 pack reuses and zero discarded meshes. Landscape pages held 54,349,568 used bytes and zero retired bytes on both returns. Model, NPC model and skeleton counters stayed near 9.06, 6.70 and 0.77 MiB at the market. Bucket refreshes fell from 1,593 to 1,167 per flight. No profiled buffer growth occurred on either flight.
- **Residual memory.** Process reads during flight and return fell from 40.4–42.7 MiB to 24.4–26.5 MiB. On cold starts working set still grew by 51–76 MiB between the two returns in both profiles. Warm runs ranged from a 72 MiB decrease to a 26 MiB increase. Reuse is visible, but two circuits cannot establish a memory plateau or exclude a leak.

## Release status

Keep automatic world preparation, GPA1 and compatible JCA1 and JSA2 archives with the [reader and override rules](#resource-decisions). The measured benefit applies to the combined animation and skin archives. Keep DDS material resolution at runtime, per-device graphics caches and lazy pipeline creation. Distribute compatible standalone games and mods with the declared JSK1 and DDS profile. Retain ordinary SDK packaging for unsupported inputs.

This decision combines Linux installation and gameplay checks, the corrected Linux combat comparison and the new Windows Vulkan measurements. It covers the engine and tools built from source. The [Vulkan follow-up](../2026-12-31-pipeline-warmup/README.md#lighting-transition-acceptance-3399) addresses the cold flight pause. Retail installer packaging, Metal performance and long-session memory stability remain outside this result.

## Recovery

Exit the game. Keep the existing base and saves. Resolve the same installation with matching tools in a fresh `JIVAT_BASE_CACHE` and verify the resulting generation before switching. For a direct catalog comparison, select the same `JIVAT_BASE` and a private cache containing only its matching `worlds` and `packed` directories. Launch the engine directly. Running `resolve` on this cache can recreate the omitted archives. Restore the original cache selection to undo this test. For a distributed mod, reinstall the last verified package and check overlay order. Do not mix files from different generations.
