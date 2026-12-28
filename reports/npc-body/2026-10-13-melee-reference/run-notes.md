#  1: native melee reference on dev-ubuntu

13 october 2026. **Verification completed: `body baseline complete`.** This is reference of the present window Jivat before the selection headless runner. Neural network, LLM and external body API did not participate in the battles.

Numerical data: [report](body-baseline.md) and [JSON with manifest](body-baseline.json). Setting up: [melee-v1](../../../evals/npc-body/melee-v1.json); mechanics and budgets: [battle-contract](../../../docs/npc-body-combat-contract.md).

| Seed | Fight time is in play | Bandit / Paladin: terminal HP | Outcome |
|---|---:|---:|---|
| 17 | 14 133 ms | 0 / 300 | Bandit died |
| 29 | 17 234 ms | 300 / 0 | Paladin died |
| 43 | 9 800 ms | 300 / 0 | Paladin died |

All six participants have different lifetime IDs, tested baseline characteristics, and native instruction queues and consume, animation hooks and full images of six guard fields. All terminal events are present; timeout, no third parties and non-melee damage.  24 measured damage events: net damage total 1040, actual loss HP — 900; difference overkill. Two incoming strikes reflected by defense.

Pictures recorded in `npc_pre_tick_animation_tags` at fixed substeps 30 Hz. p95 maximum interval of images for each participant - 66 ms, in addition recorded state transitions. Total observed intervals `prehit` — 66–1134 ms `defence` — 466–467 ms, `def_window` — 33–767 ms. Censored intervals are excluded from quantiles and are visible in JSON. `def_par_window` non-activated. Metadata `T_1HPARADE_0*`  25 fps, 600 ms total and `[0,480]` security windows; `S_1HATTACK` containing hit/combo windows inside 4560 ms sequence.

This is engine predicates, not universal windup/hit/recovery labels.  `isJumpBack` is also true in the block; there is no consume `MV_JUMPBACK` in the series. `native_attempt` counts all `set_anim`/`do_attack` hooks, including draw/idle/hit reaction, and may carry the latest choice ID, or primitive 0. Such intervals are not a delay policy. The right ones for BC observation/action boundaries it will appear after the general resolver and API.

## Assembly and loading

- Host: `dev-ubuntu`, User Catalog `~/gothic-ai/body-baseline/`; GCC/G++ 15.2, CMake 4.2.3, Ninja 1.13.2, `RelWithDebInfo` (`-O2 -g -DNDEBUG`). Toolchain Vulkan Headers/glslang fixed `vulkan-sdk-1.4.341.0`; commits and hashes are given in manifest.
- Renderer: lavapipe / llvmpipe LLVM 21.1.8 via Xvfb 640×480. Only chosen CPU Vulkan ICD; renderer don't RTX 3090.  renderer window is still present, so stage 2 is not closed with this launch.
- Own transient user unit: CPUQuota 200%, Nice 10, MemoryMax 12 GiB, TasksMax 128, RuntimeMax 900 seconds, two lavapipe worker threads. The assembly also used two jobs with Nice 10.
- Measurement `/usr/bin/time -v`: wall **508,12 with**; user CPU 677,83 s + system CPU 163,10 s; CPU 165%; maximum RSS **2 106 764 KiB**; swaps 0; exit 0. Systemd separately peak cgroup memory 1,6 GiB. These are different memory meters, their values are not combined.
- Each record bench reported **8% simulated / wall speed**; total time of three fights – 41,167 game seconds. Pacing realtime was on, but renderer fall behind 451 381 ms. This is not real-time latency test, accelerated throughput and does not freeze GRU.
-  shared GPU had a 23 608 MiB used / 516 MiB free, end-of-life 22 159 / 1966 MiB. This is the total load of other people’s / current services, not an expense renderer. `gothic-voxtral`  `gothic-voxcpm` was `active/running` before and after. Latency ASR/TTS/Strands under joint load was not measured; production containers, Docker the system packages were not changed.

For Linux, three small compatibility edits were needed: direct include `<algorithm>`, removal of assignment in immutable RapidJSON `GenericStringRef`  GCC 15 and Vulkan sampled-image usage Q attachments/storage images. The latter separates the actual sampling support from the blit automatic mipmaps: R11G11B10UF on lavapipe supportive samplingbut not BLIT_DST. Pixmap/mipmap path unchanged. Support for image usages is provided [format feature flags Vulkan](https://docs.vulkan.org/refpages/latest/refpages/source/VkFormatFeatureFlagBits.html).

Failed startup/diagnostic launches are saved separately and not included in baseline. The final reference is removed by the normal build after the download fix (`-g2`, NotR) and Vulkan usage; ASAN was a separate diagnosis. Before headless refactor, this instrumented source and binary are stored without changing native queue/RNG/combatant.

## Where it's saved reference

On the server: `~/gothic-ai/body-baseline/runs/melee-reference-stage1-v4/` — `events.jsonl`, `manifest.json`, `bench.log`, `game.log`, `launcher.log`, `resources.txt`, original `source.patch`, `source.tar.gz` archive, and `reference/Gothic2Notr`. Binary hashes and all source codes checked before archiving; manifest it also contains all hashes 308 asset files, scenario/config, save and settings. Private game assets/save and binary is not included in Git.

Local ignored copy of data: `data/npc-body/reference/melee-reference-stage1-v4/`; compact report is stored in this catalog `reports/`. The Binary remains on the server. Re-launch:

```sh
scripts/body-baseline-remote.sh all melee-reference-new
```

Verification: Linux engine build successful; targeted reporter suite — **15 passed**; three-wayseed the series ended and reporter took her with her exit 0. The game/models on Mac were not launched. Three seeds give instrumented referencenot statistical assessment of the quality of the controller or evidence bitwise determinism.

## Next Next post gate

The 2 step should remove graphics device/render/audio playback and save CPU animations animation tags, root motion, damage perceptions and native queue semantics  reference. Short `def_window` 33 ms requires preservation transitions/events: periodic 20 Hz alone does not cover all windows. Recovery/interruptibility are described by code and metadata; a separate scripted run of all primitives mask parity, realtime command latency, four-four NPC and training is carried out in the following stages.
