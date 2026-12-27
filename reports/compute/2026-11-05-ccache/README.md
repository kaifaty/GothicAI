# The compiler's total cache on Mac

5 november 2026, the user's decision after analyzing the consumption of test resources.

## Goal and acceptance

Each worktree has its own engine build, and the compiler cache on Mac was not. The new task reassembled the entire engine: about 1750 steps and 30–60 minutes of CPU time, although usually several files changed. At the time of parsing on Mac lay 21 such assembly.

Acceptance: the second worktree on the same commit almost does not compile, the engine assembled from the cache passes the contract, editing the file reassembles only it.

## What did you learn

- **ccache.** The cache key includes paths and a work directory. `base_dir` translates paths within the directory to relative, `hash_dir=false` removes the working directory from the key.
- **`base_dir`.** The management does not advise the value of `/`: system headers will also become relative, and their path depends on the depth of the headers worktree. Worktree they are rooted in different roots, so `base_dir` is the root of their roots checkout.
- **Compiler.** `/usr/bin/c++`  macOS is a `xcrun` wrapper, its file does not change when updated Xcode. The time check of the file is not suitable, it is necessary `compiler_check=%compiler% --version`. She's worth about 19 ms on a call.
- **PCH.** Jolt is collected with a precompiled header, and such compilations ccache does not cache without weakening checks. On Ryzen is 25 072 non-cache call from 189 831.  Mac PCH is turned off via `CMAKE_DISABLE_PRECOMPILE_HEADERS`: all Jolt source codes include `Jolt.h` itself.
- **Ryzen.**  ccache is already working through [`scripts/ryzen-build.sh`](../../../scripts/ryzen-build.sh): hits 72,7%. The script transmits launcher explicitly, empty at `RYZEN_CCACHE=0`. The module only works on macOS and does not touch the specified launcher.

## Implementation

[`Jivat/cmake/CompilerCache.cmake`](../../../Jivat/cmake/CompilerCache.cmake) puts launcher for C, C++, Objective-C and Objective-C++ if found `ccache`. The settings are transmitted in launcher arguments, so a separate config on the machine is not necessary. Cash lies in `~/Library/Caches/ccache`, limit 20 GiB. Disable switch — `-DJIVAT_CCACHE=OFF`. Installation: `brew install ccache`.

 Codex (`~/.codex/checks/gothic/mac-contract.sh` and `engine-targets.sh`, outside git) collected in 6 streams (`CHECK_JOBS`) and with `nice 10`, not to take Mac away from the user.

## Measurement

Build `Gothic2Notr` and `content-convert` plus test target, 6 streams, `nice 10`. Mac it was under a different load: average load 57–99.

| | Compiler calls | Hitting | Time | Processor (user + sys) |
|---|---|---|---:|---:|
| First build, empty cache | 876 | 0 | 423 s | 1627 s |
| Another worktree at another disk root | 876 | 874 (99,8%) | 57 s | 131 s |

- One of the two misses is `mesh_gltf_test.cpp`: the `-D` is embedded in the absolute path of worktree, such an object must be its own. All of these goals are six. The second miss didn't make sense.
- Cash after full assembly takes 0,4 GB with compression.
- The engine from the cache passed `gothic-vob-layer-test` (3115 checks) through `mac-contract.sh`, 60 with the launch.
-  `common/world/world.cpp` edit gave 1 a miss from 1 call, pullback - 1 hit from 1.

Both builds stopped at the `gothic-mesh-gltf-test` link: the goal is needed `Tempest::VulkanApi`, which is not in the assembly under the Mac. This does not apply to cache, the other goals have been completed. The game was not played with this assembly.

## Limitations

- Cache does not cover steps that do not go through the compiler: shaders, `shader.cpp` (19 s), linking. They are the majority of the remaining 131 s
- `DW_AT_comp_dir` in debugging information, it refers to worktree, which assembled the object first. The file name is relative (`../common/world/world.cpp`), so lldb can open the source of someone else's worktree or not find it if it is deleted. Address → file: the line works.
- Existing assemblies in the first configure will be reassembled once: all objects change the team. The new code at the same time falls into the cache, repeated assemblies from it take the finished.
