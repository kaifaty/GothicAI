# Prepared resource acceptance

[Stage 21.10](https://github.com/kaifaty/GothicAI/issues/3309) tests the default loader separately from optional experiments.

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
| Shaders | Keep automatic per-device disk caching and lazy creation | [Pipeline warmup](../2026-12-31-pipeline-warmup/README.md) remains opt-in for [#3399](https://github.com/kaifaty/GothicAI/issues/3399). Check cold draws separately from repeated ones. |
| SDK games and mods | Use JSK1 and DDS for the declared distribution profile | Keep ordinary SDK packages for inputs outside its [limits](../../../docs/modding.md#prepared-game-and-mod-packages). |

## Installation

The Linux game check started from a local native Night of the Raven catalog (`c946f567302f`, file manifest SHA-256 prefix `a9b8c2614d37`) in a fresh cache. The first resolve prepared four worlds, 3,977 clips, 260 rigs, 316 skins, 61 morphs and 1,351 static meshes. A second resolve reused the generation with no conversion jobs. This exercises a clean derivative install. Original archive import is a separate step.

The rebuilt standalone island completed its 900-frame route with four crossings, 14 loads, five unloads, one jump and one landing. The trace covered 1,460 paths and found no forbidden access. Both island runs logged four unavailable sky layer names and an absent light preset index. The final trace includes successful opens of all four generic day and night DDS layers used by the [sky fallback](../../../Jivat/common/graphics/sky/sky.cpp). The [island view](../../../Jivat/island/program/islandview.cpp) supplies its lights directly. No unknown light preset or missing texture diagnostic followed.

The three SDK scenes passed again after relinking with the final renderer. The check installed three packages into an empty directory with a private home and engine core. With both mods installed, the scene selected BLUE and 46 frames. Updating the order to put mod A last selected RED and 31 frames. A truncated JSK1 failed digest verification and left the active game pointer unchanged. Disabling both overlays then loaded CLOTH and 16 frames. Each scene checked the Luau player and a 4×4 DXT1 texture. File tracing found no source GLB or converter opens.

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

## Release status

Keep current defaults unchanged. The prepared profile improves cold startup and working set on Windows, with an additional 88.39 MiB on disk. One matched warm pair cannot establish repeatability. The SDK and island checks passed, as did the controlled walk, portal and dialogue. The [follow-up](#combat-parity) meets the bow limit and records a separate sampled pose on Linux. The Windows comparison predates the fix. Keep release acceptance open. These results cover the Linux engine and converter from source. They do not certify a packaged installer or a Metal build.

## Recovery

Exit the game. Keep the existing base and saves. Resolve the same installation with matching tools in a fresh `JIVAT_BASE_CACHE` and verify the resulting generation before switching. For a direct catalog comparison, select the same `JIVAT_BASE` and a private cache containing only its matching `worlds` and `packed` directories. Launch the engine directly. Running `resolve` on this cache can recreate the omitted archives. Restore the original cache selection to undo this test. For a distributed mod, reinstall the last verified package and check overlay order. Do not mix files from different generations.
