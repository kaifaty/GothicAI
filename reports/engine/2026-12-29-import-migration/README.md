# Gothic II migration and recovery

Use the [migration steps](../../../docs/asset-migration-converter.md#migrate-a-gothic-ii-installation)
before changing an existing installation. This check covers the Russian Gothic II Night of the Raven
installation and the paired Linux game and tools archives from [#3115](https://github.com/kaifaty/GothicAI/pull/3115)
at `f5dc8ae0a73e2e8c3feadef8890fe144f4526100`. Both archive checksums passed.
The game ran separately from the tools with settings only. The original installation was used for
conversion and the physical dialogue comparison. Polish Gold, other editions, arbitrary mods and
saves created by older engine binaries were outside this run.

## Cold and warm selections

Compared with the [pre-split baseline](../2026-12-28-import-baseline/README.md) using
[import_baseline.py](../../../scripts/content/import_baseline.py). The clean cache had no store.
The combined base includes programs. The game uses the native projection.

| Selection | Previous fingerprint prefix | Clean SHA-256 fingerprint |
|---|---|---|
| Combined | `4acc66917884` | `7224e84d8e0a0180486f247ecd9d796b41ec0708b1f9cfae31a9c54ff3b96c2f` |
| Native | `adf665080f03` | `2c163fd225d5650bb87569232eceee2131cfef728b2575d1f6f9044853d1f7f8` |
| Video | `36e4d6c3441b` | `36e4d6c3441ba37104216f95745e2f745768f5bd08708c5697edb9220eacc881` |

The [import digest](../../../sdk/content/native/cmake/BaseFormat.cmake) tracks implementation inputs
separately from reader compatibility. The combined importer stamp changed from `b8ec33232754…`
in #2910 to `7afc2a187c45…` here. The reader format stayed at `54b59a8c9c79…`.
In both profiles, four WENT v8 indexes became v9 with one additional page file per world.
No other inventory payload changed and none disappeared. All 37,105 combined and 37,087 native
payload paths and hashes matched the corresponding standalone #2910 inventories.

- The four index headers yielded 10,106, 2,223, 23,223 and 7,797 placements in the same world order
  before and after migration (43,349 total).
- Both profiles preserved 897 items, 1,002 NPCs, 1,156 routines, five placement definitions,
  6,192 waypoints and 20,826 dialogue blocks. The baseline digests matched for 30,078 sampled keys
  and 13,473 sampled links. This comparison does not enumerate every runtime relationship.
- Both [server checks](../../../server/tests/test_storygraph.py) passed, including the physical OU
  checksum, decoded Windows-1251 mapping, metadata and overrides.

All three warm selections returned the same paths and preserved names, sizes and modification
times. Both base captures passed `--compare` against their own first pass. The 21 converted videos
and their index matched the original baseline by SHA-256. Both import logs contain the same two
frame fallbacks with retained audio.

## Replay and rollback

The [Mod Kit driver](../../../scripts/check_modkit_ui.py) completed all three scenarios on the old
native base. Crafting consumed four blanks and saved two blades in slot 7. Save inspection found the
mod. With the mod missing, quick and regular loads rejected the copied save without changing the
session or the slot bytes. The HUD checks passed.

The same Linux build loaded a copy of slot 7 on the restored new native base with the example mods
re-enabled. Inventory assertions found two blades and zero blanks. Two consecutive playbacks from
the restored video cache completed all 325 frames each and the scenario finished.

With the store disabled and only settings present, a deliberately absent native fingerprint returned
exit status 1 and no selected path. Re-selecting the previous native directory via `JIVAT_BASE`
passed the original baseline comparison. Rollback requires keeping the previous working directory.

## Recovery

Back up the complete native directory under `base/<native fingerprint>` and the video directory under
`base/videos/<video fingerprint>` in a private store. Record the fingerprints separately. An authored
world snapshot alone cannot replace either backup. Use the matching tools in a fresh shell. Set
`STORE` to the mounted store root, `CACHE` and `EMPTY` to two unused absolute paths and `BASE_ID`
and `VIDEO_ID` to your own saved fingerprints.

```sh
set -e
mkdir "$CACHE" "$EMPTY"
unset JIVAT_BASE
export JIVAT_BASE_CACHE="$CACHE" JIVAT_BASE_STORE="$STORE"
export JIVAT_BASE_FINGERPRINT="${BASE_ID:?}" JIVAT_VIDEOS_FINGERPRINT="${VIDEO_ID:?}"
content-convert resolve "$EMPTY"
content-convert resolve-videos "$EMPTY"
export JIVAT_BASE_STORE=''
content-convert resolve "$EMPTY"
content-convert resolve-videos "$EMPTY"
```

Check both paths on the offline repeat. A video warning from `resolve` can leave a playable base
without videos, so require `resolve-videos` to succeed. To rebuild derived caches from a working native
directory, select it via `JIVAT_BASE` with a fresh `JIVAT_BASE_CACHE` and run `resolve` again.

On Linux, two local stores supplied the new native base and the previous video set to an empty cache
with only settings available. The regenerated packed and world caches matched all 1,522 file hashes
from the clean import. Both selections then worked with the stores disabled. The Linux replay used this cache.

On macOS, the reference converter pinned by the world lock restored the native base
(`b4cd92ddc588…`) from a separate NAS directory and the videos from the existing NAS video store.
The cache started empty. We supplied an empty directory in place of the original game and selected
each part by fingerprint, changing `JIVAT_BASE_STORE` between the two stores. With the store then
disabled, both selections returned the same local paths. All 37,085 native files matched the
verified source inventory and identity, and all 21 videos and their index matched by SHA-256.
For the inventory comparison only, we excluded macOS `._` sidecars after checking their AppleDouble
magic. This recovery used the pinned reference tools, separate from the Linux archive replay.

## World pin

For a versioned world, use the configured private project home and a new destination. The first
command checks the reference tools and installation and performs a temporary restore. The second
restores the editor project, inputs and game layer from the vault without the original installation.

```sh
python3 scripts/content/world/world_project.py verify --home "$PROJECT_HOME" --ref "$REV"
python3 scripts/content/world/world_project.py restore --home "$PROJECT_HOME" --ref "$REV" --out "$DEST"
```

The [world lock](../../../data/content/world.lock.json) selects its own reference native base.
Do not substitute the clean import fingerprint. The Linux and Windows build headers passed
`python3 scripts/content/world/world_lock.py HEAD --build-format "$HEADER" --out "$PLATFORM"`.
Both confirmations matched the tracked lock byte for byte. On macOS, both world commands above
passed against the same revision in an isolated project home. The permanent restore populated a
new destination directly from the NAS. The verification used the reference installation and returned
the tracked lock. No pin change was needed.

The release check rejected the pair
without signed restore evidence. The two synthetic history and signing checks passed with a test key.
No production attestation or release was issued.
