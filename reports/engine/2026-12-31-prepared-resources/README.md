# Prepared resource acceptance

[Stage 21.10](https://github.com/kaifaty/GothicAI/issues/3309) tests the default loader separately from optional experiments.

## Protocol recorded before running

Use revision `8481f910b73884ebe7978cc5a8ea285d1a9516cb` and the same executable for both profiles. Keep the same locally converted Gothic II expansion, empty overlay order, static GPA1, prepared world files, shader settings and automatic simulation. Use separate cache roots. A uses the pre-epic catalog readers with no animation or skin archive. B includes JCA1 and JSA2 with JMP1. Keep experimental pipeline warmup off in both. This isolates the runtime archive changes. It cannot attribute gains to earlier compiler, material or streaming changes shared by the two profiles.

Linux acceptance covers an isolated island, the SDK installation and updates, and paired NEWWORLD recordings of normal walking, weapon use, a spoken line, a portal and return, plus material and shadow views. Require equal action and contact events, matching animation phases, feet and weapon anchors within 1 cm, speech within one 30 Hz frame, no missing textures or new silhouette defects. Inspect matching frames. Record unmatched states separately. Allow six build/check cycles, fourteen game starts including reserve and one hour of queue waits.

Use a separate Windows benchmark build before one exclusive session. Use the same 2560×1440 window, settings and seed 73030 on the market walk, harbour, forest and return in `streaming-physics-khorinis`. Run AB then BA. Each arm starts with an empty application pipeline cache then immediately repeats with its own warm cache. Retain OS file caches and driver caches. Measure preparation separately on empty and populated derivative directories. Allow four spare launches for interference on top of eight planned starts and two hours of queue waits.

Check idle CPU and GPU before measurement. Reject competing builds, games and measurements with sustained background CPU above 10%. Report individual results and spread by cache state. Require no data or quality regression, no repeated rise over 5% in time to control or frame p95/p99 and no repeated peak memory increase over 64 MiB. Treat overlapping noisy results as inconclusive. Keep first-use and return spikes visible. Do not equate committed bytes with residency or sum overlapping owners.

## How it works now

The converter prepares [worlds and resource archives](../../../docs/asset-migration-converter.md#reading-importing-and-preparing-caches). The runtime looks for compatible files in the selected base cache. No experimental switch is needed. A project can ship [prepared packages](../../../docs/modding.md#prepared-game-and-mod-packages) without shipping authoring models.

With `JIVAT_LOADPROBE=1`, search the game log for `[loadprobe-ready]`. Both timestamps use the existing monotonic load clock. `npc_body` records the first nonempty NPC body after rig binding. `npc_pose` records the first update that reports `changed` with an NPC body. This includes empty layer updates, a retained pose during a sample retry and deferred skeleton work. It cannot certify the first fully sampled pose. The separate JCA1 `first_pose_ns` measures first request to first cache entry. Each marker fires once per process. They can describe different actors. Check the first rendered frame and the character captures separately. Leave the probe unset during ordinary play.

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

The rebuilt standalone island completed its 900-frame route with four crossings, 14 loads, five unloads, one jump and one landing. The trace covered 1,460 paths and found no forbidden access. Both island runs logged four unavailable sky layer names and an absent light preset index. The route and isolation checks passed with those warnings.

The SDK scene checks used the previous stage’s package contract binary before relinking the updated renderer. Repeat them with the final binary for release sign-off. It installed three packages into an empty directory with a private home and engine core. With both mods installed, the scene selected BLUE and 46 frames. Updating the order to put mod A last selected RED and 31 frames. A truncated JSK1 failed digest verification and left the active game pointer unchanged. Disabling both overlays then loaded CLOTH and 16 frames. Each scene checked the Luau player and a 4×4 DXT1 texture. File tracing found no source GLB or converter opens.

## Linux gameplay

Use NEWWORLD at noon, seed 73013, 800×600 Vulkan offscreen with 48 kHz loopback. Compare by segment and simulation frame at 30 Hz. No overlay packages were active. The Linux profiles logged the static cache and both NPC timestamps. Only B opened JCA1 and logged prepared skin and morph reads. On the view route B read 82 clips (1,674,708 bytes, 490,468 ns to the first ready cache entry) with zero decode failures or budget misses.

| Check | Paired observation |
|---|---|
| Walk at the market | Hold forward for 3 s in walk mode toward `NW_CITY_MERCHANT_PATH_09`. All 162 rows agreed on body state, layers, root, contact weights and both post-IK ankle and toe positions. Maximum displacement was 415.83 cm. Each foot crossed the 0.5 support threshold six times. The side views showed matching weight shifts and stops. |
| Portal from the farm to the tower valley and back | All four checks passed on each side. The same entity lost its body and proximity registration in transit and regained both at the destination and on return. First captures after the readiness checks showed the hero on the ground. RGB mean absolute error was below 0.001 at the destination and 0.681 on return on a 0–255 scale. |
| Recorded Xardas line | `DIA_Addon_Xardas_Hello_14_00` had 263 active speech frames out of 441 on each side. Line clocks, voice inputs, mouth opening and blink weights matched. Audio envelope lag between profiles was zero frames. Both had the same one-frame offset between audio and mouth. |
| Materials, shadows and first character view | At the market, harbour, forest and market revisit, respectively 51, 1,566, 0 and 99 of 480,000 pixels differed. Per-view RGB p99 error was zero. Two pixels differed by more than eight levels on return. Side-by-side inspection found no new missing materials, shadow gaps or silhouette changes. The first Xardas close-up had RGB p99 error 1. |

The views and movement logs each contained the same 23 unresolved texture names on both sides, including alternate armor and body textures. There was no additional lookup failure in B. The strict zero-missing-textures criterion remains open until the shared warnings are accounted for.

An initial transfer rehearsal timed out waiting for texture demotions with deterministic settling enabled. Another run yielded the GPU to the island. Exclude both. For the completed route, let the walk finish before repositioning, turn off deterministic settling during the live portal and restore it for the face capture.

### Interaction check

Hostile rats interrupted the tower conversation. In the separate spoken-line pair they hit the player seven times in A and twelve times in B. The hero's roots diverged by up to 121.30 cm during that segment. The subsequent bow sequence had equal root positions and release frames 67 and 153, but the hand differed by 2.99 cm at frame 5. Both shots struck the environment. This exceeds the 1 cm limit. These runs support the facial comparison only for the matched voice inputs. They cannot establish combat or interactive dialogue parity.

The isolated control cleared nearby opponents in the test session. Two shots hit the target at 968 cm and 962 cm, first a limb and then the body. The first dialogue choice produced 267 active frames for Xardas. A matched prepared run is still required.

## Windows performance

The profiled game and both converters built successfully. For the control converter only, omit the calls `ClipCook::prepare(base,key,false)` and `SkinCook::prepare(base,key,false)` in `ContentPrepare::prepareResolved`. The two profiles share the game executable, including the two timestamp probes added here.

Three exclusive reservations were cancelled before gameplay. One stopped during NPC import, one never started and the last stopped during staging of the existing native catalog. No full import or valid game pair completed. No timing or memory verdict is available. The comparison needs full import and incremental resolution, distribution and read bytes, process start to world check, both NPC timestamps, publication, lazy pipeline creations, frame percentiles and maxima, process peaks and steady state, device allocation and local usage at departure and return. Keep application cache state separate from driver and filesystem caches.

## Release status

Keep current defaults unchanged. The SDK and island checks passed, as did the controlled walk, portal and spoken line. Full acceptance remains open pending a timestamp for the first fully sampled pose, classification of missing texture references, a repeat of the SDK scenes on the final binary, the paired interaction check and the exclusive Windows measurements. These results cover the Linux engine and converter from source. They do not certify a packaged installer or a Metal build.

## Recovery

Exit the game. Keep the existing base and saves. Resolve the same installation with matching tools in a fresh `JIVAT_BASE_CACHE` and verify the resulting generation before switching. For a direct catalog comparison, select the same `JIVAT_BASE` and a private cache containing only its matching `worlds` and `packed` directories. Launch the engine directly. Running `resolve` on this cache can recreate the omitted archives. Restore the original cache selection to undo this test. For a distributed mod, reinstall the last verified package and check overlay order. Do not mix files from different generations.
