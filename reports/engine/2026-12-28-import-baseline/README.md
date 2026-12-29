# Gothic II import baseline

[Issue #2902](https://github.com/kaifaty/GothicAI/issues/2902) records the behaviour to preserve when separating the importer, content SDK and Jivat tools. Compare like editions, locales and build configurations. Keep installs, saves, converted data, raw diagnostics and dialogue text private.

## Selection contract

Run `content-convert COMMAND "$INSTALL"`. Each successful resolver waits for any pending publication it requested and writes one selected path and a newline to stdout. Progress goes to stderr. A thrown error returns 1 and invalid usage returns 2. See [the dispatcher](../../../scripts/convert/convert.cpp), [store selection](../../../Jivat/common/basestore.cpp) and [import callbacks](../../../Jivat/common/basestoreimport.cpp).

| Command | Main data | Derived work and result |
|---|---|---|
| `resolve-base` | Select or import the combined base with program records. | Print the combined base directory. Skip world, packed mesh and video preparation. |
| `resolve` | Reuse a native catalogue or ensure a combined base and build a native projection. | Prepare eligible worlds, optionally pack meshes, then attempt separate video selection. Print the native base directory even when video selection warns. |
| `resolve-videos` | Skip main base selection. | Select or build the video base and print its directory. Video selection errors fail this command. |

- For an isolated import use a fresh `JIVAT_BASE_CACHE`, set `JIVAT_BASE_STORE` to an empty string to disable the shared store, and unset explicit selections. Normal archive discovery excludes mod archives. Keep the same cache for the second pass.
- Direct invocation with nonempty `JIVAT_BASE` takes precedence over `JIVAT_BASE_FINGERPRINT` for the main base. Pass a combined directory to `resolve-base` or a native directory to `resolve`. A wrong profile fails without automatic replacement. At this baseline automatic native selection requires catalogue v10. Explicit native selection accepts v8 through v10 subject to validation.
- A main fingerprint selects a matching ready part from cache or store without enumerating installation archives. An unavailable pin fails. A combined pin can supply the source for projection when the native probe fails. Video selection has its own `JIVAT_VIDEOS_FINGERPRINT`. An explicitly empty video pin skips videos in `resolve` and fails in `resolve-videos`.
- At launcher level [base-ensure.sh](../../../scripts/base-ensure.sh) skips conversion entirely when either main selector is nonempty. Otherwise it invokes `resolve` and redirects its stdout to stderr. [The launcher test](../../../scripts/tests/test_base_ensure.py) checks dispatch, spaces in paths and error propagation. Skipping preparation alone does not validate the selected base.
- [World preparation](../../../Jivat/tools/prepare/worldcook.cpp) handles nonempty chunk manifests without an embedded cooked index. A world preparation exception fails resolution. Packed mesh work requires a build with `CONTENT_CONVERT_PACKED_MESH` and an unset `JIVAT_PACKED_MESHES`. A packing failure warns and allows source assets. Compare the derived caches separately from immutable base files.

## Projection boundary

The combined base supplies a matching game, menu and dialogue selection and the program records used to compute native definitions. The production projection drops the entire `programs/` tree including its index, legacy `*.dat` files, `game-bindings.json`, `symbols.json` and `program-symbols.*`. It retains the prepared story graph, output units and selected definitions, writes the native catalogue and world placements, and binds its own fingerprint to the source fingerprint, source manifest digest and catalogue version.

Compare each profile with its own baseline. A native projection cannot reconstruct the original bytecode or the full symbol table. Keep the combined base for offline operations that require programs. A metadata-only no-programs fixture is also unsuitable for launching the game.

## Migration replay

These are repeatable acceptance scenarios. Count a run only when its required inputs and assertions are present. Record skipped checks separately.

1. For the mod and save case, use [the existing Mod Kit driver](../../../scripts/check_modkit_ui.py) inside a queued Linux GPU job with a matching prebuilt `GAME_BIN`, `GOTHIC_DIR` and native base. Run `TEMPEST_OFFSCREEN=1 python3 scripts/check_modkit_ui.py --host local --no-build --out .bench-out/import-replay` on that worker. It runs three benches. The crafting pass uses the example mods, forges two blades, consumes all four blanks and saves slot 7. Save inspection must list `ember_smithing`. With that package disabled, both quick and regular loads must reject the save, preserve the current session and leave the copied slots byte-identical. The driver also checks the v1.1 HUD. Keep the original save outside the run directory for replay against the candidate build.
2. On a worker with the matching original installation, combined base from `resolve-base` (the checks require `programs/programs.json`) and offline tool at `Jivat/ai_bridge/storygraph/build/storygraph`, set `GOTHIC_DIR`, `GOTHIC_INSTALL` and `JIVAT_BASE` for that edition. From `server/` run `uv run pytest -q -rs tests/test_storygraph.py -k 'native_ou_matches_the_complete_legacy_server_view or native_ou_metadata_and_overrides_preserve_the_graph'`. [These checks](../../../server/tests/test_storygraph.py) compare the physical output-unit digest and decoded line mapping, then exercise metadata and overrides. Repeat for the supported Windows-1251 source and Polish Gold Windows-1250 source when available. A prepared-only worker cannot prove parity with physical OU bytes. Publish only aggregate results.

## Stop conditions

Stop migration on unexplained differences in record counts, stable keys, reference targets, placements or localized line mappings. Reject a changed fingerprint or manifest for unchanged inputs within the same profile until a versioned migration explains it and verifies old-base compatibility. Also stop on mutation of a valid warm base, acceptance of an incompatible selection, replacement of working data by an incomplete result, or regression in mod identity or save handling. Investigate time and size changes under comparable conditions before drawing performance conclusions.

## Reproduce the measurements

Build the in-tree `content-convert` target with the engine so that packed mesh preparation is available. Set `TOOL` to that executable, `INSTALL` to the original installation and `OUT` to a new private directory on a worker with sufficient disk space. Run from the repository root in an isolated job. Keep reports outside the selected base. This example uses Bash and GNU time.

```bash
set -euo pipefail
mkdir -p "$OUT"
export JIVAT_BASE_CACHE="$OUT/cache" JIVAT_BASE_STORE=""
mkdir "$JIVAT_BASE_CACHE"
unset JIVAT_BASE JIVAT_BASE_FINGERPRINT JIVAT_VIDEOS_FINGERPRINT JIVAT_PACKED_MESHES JIVAT_NATIVE_SCRIPT_AUDIT
check=scripts/content/import_baseline.py
"$TOOL" --self-test
python3 "$check" --self-test
for cmd in resolve-base resolve resolve-videos; do
  for pass in first repeat; do
    f="$OUT/$cmd.$pass"
    /usr/bin/time -f '%e %M' -o "$f.time" "$TOOL" "$cmd" "$INSTALL" >"$f.path" 2>"$f.log"
    test "$(wc -l <"$f.path")" = 1
    base=$(cat "$f.path")
    test -d "$base"
    find "$base" -type f -printf '%P %s %T@\n' | LC_ALL=C sort | sha256sum >"$f.state"
    if [[ "$cmd" != resolve-videos ]]; then
      args=()
      if [[ "$pass" == repeat ]]; then args=(--compare "$OUT/$cmd.first.json"); fi
      python3 "$check" "$base" "${args[@]}" >"$f.json"
    fi
  done
  cmp "$OUT/$cmd.first.path" "$OUT/$cmd.repeat.path"
  cmp "$OUT/$cmd.first.state" "$OUT/$cmd.repeat.state"
done
for cmd in resolve-base resolve; do
  JIVAT_BASE=$(cat "$OUT/$cmd.first.path") JIVAT_VIDEOS_FINGERPRINT="" \
    "$TOOL" "$cmd" "$OUT/no-install" >"$OUT/$cmd.explicit.path"
  cmp "$OUT/$cmd.first.path" "$OUT/$cmd.explicit.path"
done
```

For a migration, retain the first JSON privately, repeat in a fresh directory and run `python3 scripts/content/import_baseline.py "$CANDIDATE" --compare "$REFERENCE"` for each corresponding profile. A nonzero exit requires investigation. Compare the printed fields separately when a planned format transition changes bytes. Validate both versions with the appropriate readers.

The [check](../../../scripts/content/import_baseline.py) verifies the file inventory against the bound manifest and hashes the identity file. It counts definition symbols for items, NPCs, routines and placement records, named waypoints per world and named dialogue blocks per output library. Placement records here are script definitions, not the population of placed scene objects. Links cover waypoint edges and ordered routine states with their destinations. The two digests sort records while preserving multiplicity. These samples complement the full file check. They cannot establish semantic equivalence of arbitrary scripts or saves.

## Observations on 0f15e2c88

One Linux run with the engine-built converter, four allocated CPU threads, Russian Gothic II with the expansion and a private empty cache. Elapsed times describe this run on a shared worker. They are not performance thresholds. The synthetic timing includes fixture creation on the first pass and validation alone on the second. It exercises the comparison script, while the separate converter self-test exercises actual import code.

- Synthetic input had 8 files (1,354 bytes), one record of each definition type, one world with two points and one dialogue block. Both passes had 7 keys and 2 links, taking 1.75 ms and 0.57 ms. Changing only a routine destination preserved the key digest and changed the link digest. Comparison rejected it. The fixture fingerprint is a placeholder of 64 ones.
- Synthetic SHA-256 values were `bc7944f40971146870938736ea48ec05794dbca8748fc3bc05cdaf6e7c0d3e60` for keys and `23704f29d68b8d7e9c0f004867ecf06d2eca4cc47c62ac07c691ae11a9879292` for links.
- The combined base contained 897 item, 1,002 NPC, 1,156 routine and 5 placement definition records, 4 worlds, 6,192 waypoints and 20,826 dialogue blocks. The converter reported one uncaptured item among the 897 records. Retain the distinction between record count and successful capture.
- An older local combined base with the **same fingerprint** had 16 fewer files, all under `ai/`. The manifests agreed on every shared entry. [AI export](../../../Jivat/common/import/basegothic_ai.cpp) discovers optional authored data from an override or the working tree. Run from the same revision and repository root with `GOTHIC_AI_GAMEDATA` unset or pin the same input directory on both runs. Treat the optional inputs as part of the migration inventory. A fingerprint alone cannot establish equal payloads.

| Command in execution order | First (s) | Repeat (s) | Selected files | Selected bytes |
|---|---:|---:|---:|---:|
| resolve-base | 552.63 | 0.28 | 37,103 | 4,391,425,132 |
| resolve | 175.32 | 0.50 | 37,085 | 4,368,807,317 |
| resolve-videos | <0.01 | <0.01 | 22 | 1,990,923,133 |

The first resolve reused the combined base, projected the native catalogue and prepared the caches and video base. Both standalone video calls were cache hits. The video importer reported 21 videos and two fallbacks to the previous frame with retained audio. Selected directory sizes exclude sibling caches. Timings exclude the independent digest pass.

| SHA-256 | Value |
|---|---|
| Combined fingerprint | `4acc6691788494166ca51bf9afa8c3eacae8570d03ba0dd66e8369d0823b958d` |
| Combined manifest | `17f411622924aaea449cfac954eb2b88b99575c8150ba8696cf9651d03b83132` |
| Native fingerprint | `adf665080f032363216046155e7b37266e2ff8610a48c15e69a837a34c7283a5` |
| Native manifest | `79de7391f2d7fc7dfdd610d8c975c456de62cb8f4b2063a5224b88d72185799b` |
| Video fingerprint | `36e4d6c3441ba37104216f95745e2f745768f5bd08708c5697edb9220eacc881` |
| Format | `54b59a8c9c79685a98d3d8f3d06ef6e14bdb5383002a92620262d27442bd2340` |
| 30,078 sampled keys | `a0fc0912184562002f1f35b97e45b519d4f577eaf0581d0c4a145936fbca89ca` |
| 13,473 sampled links | `e7257fab585e0b530308122cddc4c5891311123f4541073cd5f127d7e53c7789` |

Both main profiles had identical sampled counts, key and link digests. Each matched its own repeat report and the cross-profile comparison failed as expected. All three selections preserved file names, sizes and modification times. Both explicit main paths resolved with the installation absent and videos disabled. Mod, save and localization replays above are procedures for migration and were not executed in this measurement.
