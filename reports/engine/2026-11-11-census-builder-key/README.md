# Automatic key of the census builder — 2026-11-11

 [#904](https://github.com/kaifaty/GothicAI/issues/904) Debt: Body Building Code and Census Rules Now Enter `PlacedCensusCache` Key via SHA-256 Sources. The print is generated during assembly `cmake -P`; dependency list — [`PlacedCensusBuilder.cmake`](../../../Jivat/cmake/PlacedCensusBuilder.cmake). `RulesVersion=3` denotes the file format with the saved builder's fingerprint.  `placedItemCensusInputs` format, census rules and other caches derivatives have not changed.

## Verification of assembly and contract

```sh
REMOTE_ENV='JIVAT_BASE_CACHE=/home/kaifaty/gothic-ai/codex-check/codex-census-builder-key-/base-cache JIVAT_BASE_STORE=/home/kaifaty/gothic-ai/codex-check/codex-census-builder-key-/base-store' \
  ~/.codex/checks/gothic/engine-targets.sh . gothic-placed-items-contract
```

 0 release: Ryzen contract passed from first launch, Mac game assembled. `censusCache` checked the non-empty SHA-256 key and separate `Builder` status, keeping `Absent`, `Hit`, `Inputs`, `Version`, `Corrupt`, World Register and Cache Off. `scripts/check.py plan` selected 0 Python tests.

 Mac and Ryzen Headings are Coinciding. Prints:

```text
A: b3940108d57c73412f3d6913267ecbba2dab4eadb61be36f155c3b4e0513036f
B: fde4f696fa80a95a4209c25bd0f4e08a6e25df14aec015ab4018c9c551f28c6e
```

In B, only an empty string is added to the end of `dynamicworld_items.cpp`  `// Census builder fingerprint invalidation probe.`. A normal `cmake --build build --parallel 12 --target Gothic2Notr`, without configuration, regenerated the title and compiled exactly two objects: `dynamicworld_items.cpp.o` and the `placedcensuscache.cpp.o` header, then relinked the game. After checking, the comment is deleted; source and header A restored bybyte. No validation comment was made in git.

Reassembly A unchanged: `ninja: no work to do.`; mtime headline — `2026-11-11 11:19:59.946582998 +0300`. The generator uses only CMake commands, without bash/Python and platform utilities;  Windows assembly was not launched separately.

## Four NEWWORLD downloads on the Ryzen

Ryzen 3950X / RTX 3080, one `gq quiet` (`e316f69d9ba4`, 12 streams application 10 GiB, GPU 2 GiB,)output 0. Inside, four `scripts/bench.sh loadprobe-idle` launches with `NO_BUILD=1`, `WORLD=NEWWORLD.ZEN`, `JIVAT_LOADPROBE=1`, `JIVAT_LOADPROBE_SERIAL=0`, `JIVAT_PLACED_CENSUS_CHECK=0`. Original mixes and textures, without external caches fracture/convex-parts. Render in `TEMPEST_OFFSCREEN=1`, 800×600, no window, sound off.

Work folder — `/home/kaifaty/gothic-ai/codex-check/codex-census-builder-key-`; absolute OUT -- hers `probe-runs/A1`, `A2`, `B1`, `B2`.  `c885037e…dfd09e` database copied to its own `base-cache`, `JIVAT_BASE_STORE` pointed to its own `base-store`. Before A1 only its own is removed `NEWWORLD.placed-census`; between A1/A2/B1/B2 cache not removed.  B build changed only comment. In all four starts - 2331 candidate, 228 admitted; one-on-one `session_end` and `rec_stop`.

| Start | Cause/result | `placed_items`, ms | Native-census-body | Census requests | LA1 |
|---|---|---:|---:|---:|---:|
| A1 | miss (absent) | 849,4 | 2331 | 1 | 4,86 |
| A2 | hit | 120,3 | 0 | 0 | 4,67 |
| B1 | miss (builder) | 857,0 | 2331 | 1 | 4,85 |
| B2 | hit | 120,2 | 0 | 0 | 4,43 |

Exact lines of the journal, in order A1, A2, B1, B2:

```text
placed item census cache: miss (absent), recomputed 2331 items
placed item census cache: hit, 2331 items
placed item census cache: miss (builder), recomputed 2331 items
placed item census cache: hit, 2331 items
```

On both hits of `physics_body count=0` and `placement_queries count=0`. `physics_prepare count=2559` — 2331 candidate and 228 Preparation of the Entitled Items Shell After Reading the Decision; the body and shell of candidates are not built until the decision is made. Warm stages of 120,3 and 120,2 ms are no slower [previous 124,0 ms (120,9–131,7)](../2026-11-03-streaming-optimisation/census-bodies.md#ryzen-fresh-start-newworld); no additional series was launched.

Full logs and assemblies logs transferred to `gq --archive` with `/mnt/shared/gothic-ai/codex-check/codex-census-builder-key-/probe-runs` (42 658 508 byte). After checking your own `base-cache` and `base-store` are deleted; the database cache and `~/.local/share/gothic-ai` data have not changed.
