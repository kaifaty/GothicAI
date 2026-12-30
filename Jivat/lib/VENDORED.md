# Engine libraries

Paths are relative to this directory. The [native content SDK](../../sdk/content/native/lib/) owns the libraries shared by the standalone Gothic II importer and the engine. The [ZenGin importer](../../converters/zengin/) owns ZenKit and its copy of libsquish.

The libraries are plain files in this repository (no git submodules). Only what the build uses is
kept: examples, tests, documentation and sample data were left out. They are not updated
automatically; to update one, copy the needed parts of a newer upstream version over its directory.

| Directory | Upstream | Commit | License | Left out |
|---|---|---|---|---|
| `Tempest/` | https://github.com/Try/Tempest | a4ac4029b848ef9f4e5636049dd657663c499a45 | MIT | `Examples/`, `Tests/` |
| `opus/codec/` | https://downloads.xiph.org/releases/opus/opus-1.6.1.tar.gz | SHA256 `6ffcb593207be92584df15b32466ed64bbec99109f007c82205f0194572411a1` | BSD-3-Clause (`COPYING`) | Only portable floating-point decoder sources and headers are included. |
| `opus/file/` | https://downloads.xiph.org/releases/opus/opusfile-0.12.tar.gz | SHA256 `118d8601c12dd6a44f52423e68ca9083cc9f2bfe72da7a8c1acb22a80ae3550b` | BSD-3-Clause (`COPYING`) | Local file reader only. The local `opus/ogg/ogg.h` forwards to Tempest's copy of libogg. |
| `../../converters/zengin/vendor/ZenKit/` | https://github.com/GothicKit/ZenKit | 083cc5f5592726aed435f8e863a6e09e92748a4d (v1.3.0-63) | MIT | `tests/`, `docs/`, `examples/`, `assets/`; ZenKit tests are not built |
| `../../converters/zengin/vendor/ZenKit/vendor/libsquish/` | https://github.com/lmichaelis/phoenix-libsquish | 53167b39beee3c7ff441c4ee6ba522c2db27dad4 | MIT | — |
| `recastnavigation/` | https://github.com/recastnavigation/recastnavigation | 6dc1667f580357e8a2154c28b7867bea7e8ad3a7 (v1.6.0) | zlib | everything but `Recast/{Include,Source}`, `Detour/{Include,Source}` and `License.txt`; local minimal CMake builds these two libraries only |
| `JoltPhysics/` | https://github.com/jrouwe/JoltPhysics | e77f175595e64cb44218cc9d9d56fc365ad0e36a (v5.6.0) | MIT | everything but `Jolt/`, `Build/CMakeLists.txt` and `LICENSE` (examples, test framework, unit/performance tests, viewer, documentation, assets and build helper scripts omitted) |
| `meshoptimizer/` | https://github.com/zeux/meshoptimizer | 9e1f07b159d3cb777f1c67ed31fc11fd117986f4 (v1.3) | MIT (`LICENSE.md`) | everything but `src/` and `LICENSE.md`; local CMake builds the library. The cluster hierarchy builder adapts upstream `demo/clusterlod.h` in `common/graphics/mesh/clusterlod.cpp` |
| `../../sdk/content/native/lib/dmusic/` | https://github.com/GothicKit/dmusic | b73b270b94714b8ec8d9d0b2a9f3a5c445da52d1 | MIT | `docs/`, `examples/` |
| `../../sdk/content/native/lib/rapidjson/` | https://github.com/Tencent/rapidjson | f54b0e47a08782a6131cc3d60f94d038fa6e0a51 (v1.1.0) | MIT | everything but `include/` (header-only) |
| `../../sdk/content/native/lib/cgltf/` | https://github.com/jkuhlmann/cgltf | 360db1a95480fe102ae9c69b27c5d101167ff5ba (v1.15) | MIT | everything but `cgltf.h` and `LICENSE` (single-header GLB parser) |
| `../../sdk/content/native/lib/TinySoundFont/` | https://github.com/schellingb/TinySoundFont | 92a8f0e9fe3c98358be7d8564db21fc4b1142d04 | MIT | `examples/`, `sfotool/` |
| `luau/` | https://github.com/luau-lang/luau | 3d91c9d5c280c95bfc4be63aac46012cf861d394 (0.748) | MIT (`LICENSE.txt`, `lua_LICENSE.txt`) | everything except `Common/`, `Ast/`, `Bytecode/`, `Compiler/`, `VM/` and licenses (`Analysis/`, `CodeGen/`, `CLI/`, `Config/`, `Inliner/`, `Require/`, `extern/`, `tests/`, `bench/`, `fuzz/`, `tools/` omitted); local minimal CMake builds the five static libraries |
| `edd-dbg/`, `../../sdk/content/native/lib/miniz/` | as in upstream OpenGothic | — | see the directories | — |

Git metadata of the libraries (`.git`, `.github`, `.gitmodules`, `.gitignore`) was not copied.

## Local changes

Keep these when updating a library from upstream.

- Tempest dispatches committed UTF-8 text separately from physical keys through Cocoa, XIM and
  Win32. Widget editing and undo preserve complete encoded characters. The text codec validates
  UTF-8, supports supplementary characters and handles unpaired UTF-16 surrogates. The Metal
  swapchain attaches its render view beneath the Cocoa text input client so resizing and focus
  changes preserve the native responder throughout the window's lifetime.

- `meshoptimizer/src/simplifier.cpp`: test edge collapses for flips and zero area in double precision in the original coordinates. Normalizing positions in single precision can change the winding of thin triangles and hide collinearity on regular terrain grids.
- `meshoptimizer/src/{meshoptimizer.h,simplifier.cpp}`: expose the positional quadric error of attribute-ranked collapses. The cluster LOD path supplies attribute weights in world units, evaluates the mean squared attribute residual, and can require all wedges of a collapse to retain their discrete tags.
- `Tempest/Engine/graphics/device.cpp`, `gapi/metal/mtdevice.mm` and
  `gapi/vulkan/vallocator.cpp`: `tempestProbeGpuBytes()` reports Metal
  `currentAllocatedSize` and live Vulkan allocations (including cached allocator pages).
  `tempestLoadProbeEnabled()` caches the exact `JIVAT_LOADPROBE=1` switch once for the
  engine and counters; ordinary runs skip GPU sampling and allocation bookkeeping.
- `../../sdk/content/native/lib/cgltf/` `cgltf.h`: removed a tab from an otherwise empty line to pass the repository's
  diff whitespace check; parser code is unchanged.
- `../../converters/zengin/vendor/ZenKit/` `Vfs::set_open_observer` (`Vfs.hh`, `Vfs.cc`): optional successful-open callback
  with the winning archive filename or host file path, set before mounting. File nodes keep
  provenance through overrides; `find` and `resolve` do not count as opens. Used only by
  `JIVAT_CENSUS`; without an observer no provenance metadata is allocated.
- `JoltPhysics/Jolt/Physics/Character/CharacterVirtual.{h,cpp}`: optional transient
  `WalkStairsDiagnostics` records the rejection stage and sweep results. The stair support test
  tests the full lookahead endpoint first, then at most four intermediate positions, checking the
  first downward hit at every position. Spacing uses contact tolerance and half the shape's inner
  radius, with a hard budget of five lookahead probes per attempt. Jivat bounds that lookahead
  by the permitted riser height, slope and capsule toe; actual forward travel is unchanged.
  This lets finite slanted risers and narrow treads work without accepting continuous steep
  slopes. Contracts live in `tests/physics_contract.cpp`.
- `Tempest/Engine/system/api/macosapi.mm`: `TEMPEST_BACKGROUND=1` starts the app without taking the
  focus and without a Dock icon (used by the test bench, `scripts/bench.sh`).
- `Tempest/Engine/system/api/macosapi.mm`: `TEMPEST_WINDOW_SIZE=<w>x<h>` sets the size of a window created
  by show mode (points; shorts are filmed in a 9:16 window, `gothic-shorts`).
- `Tempest/Engine/system/api/x11api.{h,cpp}`: the same `TEMPEST_WINDOW_SIZE` on X11, in pixels, with the size
  fixed by WM hints; with it a minimized window gets that size instead of the whole screen (the test bench
  on Ryzen).
- `Tempest/Engine/sound/sounddevice.{h,cpp}`: `TEMPEST_AUDIO_LOOPBACK=<rate>` opens an OpenAL loopback
  device instead of the speakers; `SoundDevice::renderLoopback` mixes the next frames of every context
  (the test bench records the game's sound in step with the frames).
- `Tempest/Engine/sound/soundeffect.{h,cpp}`: `setLooping`, `setCurrentTime` and `setLowPass` (`AL_FILTER_LOWPASS`): the
  voices of running water and the muffled sound under water (`common/world/watersound.cpp`, `worldsound.cpp`).
- `Tempest/Engine/sound/sound.{h,cpp}`: `Sound::samples16` gives the decoded samples of a sound (lip sync
  measures the loudness of a voice line, `common/graphics/mesh/lipsync.cpp`).
- `Tempest/Engine/gapi/vulkan/vdevice.h`, `gapi/directx12/dxdevice.h`: `TextureFormat::RG16F` (added for Metal with
  MetalFX Temporal) maps to `VK_FORMAT_R16G16_SFLOAT` and `DXGI_FORMAT_R16G16_FLOAT`: the G-buffer's motion vectors.
  In `gapi/metal/mtdevice.mm` it is also a storage format: compute shaders write the velocity of the water solver.
- `Tempest/Engine/gapi/metal/mtshader.cpp`: shader compile errors (SPIRV-Cross and MSL) go to `Log::e` in
  every build, not only without `NDEBUG`; the MSL source is still dumped only in debug builds. The
  unconditional `Log::d(msl)` of every mesh shader is removed (with `-ms 1` it put about 24 000 lines
  into `game.log`).
- `Tempest/Engine/gapi/metal/mtshadercache.{h,cpp}`, `mtshader.{h,cpp}`, `mtdevice.{h,mm}`, `gapi/pipelinecache.{h,cpp}`,
  `graphics/device.{h,cpp}` and `Engine/CMakeLists.txt`: on-disk cache of the SPIR-V -> MSL translation
  (`Device::setShaderCacheDirectory`). The translation itself moved into `translate()` unchanged; the result
  (MSL, buffer-size flag, final binding table) is cached under a CMake-computed hash of SPIRV-Cross and of the
  translator sources plus the device-dependent options. Verify mode re-translates on every hit and aborts on any
  difference.
- `Tempest/Engine/graphics/renderstate.h`, `gapi/metal/mtpipeline.cpp`, `gapi/vulkan/vpipeline.cpp` and
  `gapi/directx12/dxpipeline.cpp`: `RenderState::setColorWriteMask` sets the written channels per color
  attachment (all by default). Blood decals change the GBuffer albedo without its alpha, which holds the
  material hint bits (`shader/blood/blood_decal.frag`).
- `../../sdk/content/native/lib/rapidjson/include/rapidjson/document.h`: `GenericStringRef::operator=` deleted (GCC 15 diagnoses the
  old one), and `memcpy` into `GenericValue`/`Member` storage goes through `void*`, as upstream does now
  (clang's `-Wnontrivial-memcall`; the engine builds with `-Werror`). The symmetric comparison operators
  call the member explicitly to prevent recursive overload resolution under GCC 13 in C++20.
- `common/daedalus/` (our VM, a copy of ZenKit's; not in `lib/`) `DaedalusVm::unsafe_call_external`
  (`vm.h`, `vm.cpp`): calls an engine function the way the `BE` instruction does. The story graph (`ai_bridge/storygraph`) computes the AI
  director's conditions with the engine's own functions through it.
- `JoltPhysics/Jolt/Geometry/RayTriangle.h`, `Physics/Collision/RayCast.h` and
  `Physics/Collision/Shape/MeshShape.cpp`: optional `RayCastSettings::mTriangleEdgeTolerance` adds a
  barycentric edge tolerance only to mesh ray queries, with matching expansion of the ray traversal
  bounds. Its default is zero; Jivat queries opt in to `0.0001f` to avoid gaps at shared edges
  of compressed triangles. Shape casts, contacts, body bounds and other shapes keep the upstream tests. Preserve this
  patch when updating the pinned Jolt version.
- `JoltPhysics/Jolt/Physics/Collision/ShapeCast.h` and `CastSphereVsTriangles.cpp`:
  `ShapeCastSettings::mUsePreciseSphereTriangleCast` defaults to false. The engine sphere query opts
  into double closest-approach tests for triangle edges and vertices, and double cross-product plane
  barycentrics, to avoid false contacts from cancellation in float quadratic and Gram products.
  Components are promoted before the products; sphere radius and bounds are unchanged. Initial
  overlap, final closest-point calculation, contact generation and normals retain native behavior.
  The 765-invocation decoded fixture reproduces native hit, fraction, contact and axis bit for bit
  and removes all 14 proven false winners. Full query dispatch is checked separately because a
  corrected early-out cutoff can expose additional BVH candidates. Evidence is in
  [the accepted physics summary](../../reports/physics/2026-10-14-jolt-stage1/validation-notes.md).
- `common/daedalus/` `DaedalusVm::unsafe_call_bl` (`vm.h`, `vm.cpp`): calls a script function the way
  the `BL` instruction does, so an override (`override_function`) runs instead of its code. The story
  graph's Interpreter checks `has_active_override` before resolving a nested graph program and uses
  `unsafe_call_bl` for overrides and VM fallback. A typed or naked override can supply a predicate.
  Both checks use the same lookup and a false predicate leaves the script available to the caller.
- `common/daedalus/` `DaedalusScript::add_int_symbol` (`script.h`, `script.cpp`): adds a global integer
  variable that is not in the compiled scripts; `from_program` keeps room for `MAX_ADDED_SYMBOLS` of them, so no
  symbol moves. The AI director's story state (`DIR_*`, graph_patch `vars`) lives in such variables and is
  saved with the scripts' own (`GameScript::loadVar` makes them again from a save).
- `common/daedalus/` `DaedalusScript::add_instance_symbol` (`script.h`, `script.cpp`): adds an instance
  that is not in the compiled scripts, of the class and with the init code of a script's instance, in the same
  room. The AI director's npc's (`DIR_NPC_*`) are such instances; the engine's `OwnSymbols` makes them again
  in the same order before a save's world loads, so the npc's of the save find their symbols by index. The
  code names its own instance (`self` in an instance's body), so `GameScript::initializeInstanceNpc` binds
  that instance to the new npc while the code runs. `../../converters/zengin/vendor/ZenKit` `DaedalusScript` still has `add_int_symbol`,
  `add_instance_symbol` and the room for them from before the VM moved. The game no longer uses them, so they
  need not survive a ZenKit update.
- `../../converters/zengin/vendor/ZenKit/` archive writers (`ArchiveAscii.cc`, `ArchiveBinary.cc`, `ArchiveBinsafe.cc`): on `_WIN32` the
  header date is written with `%#d.%#m` instead of glibc's `%-d.%-m`. The Microsoft CRT has no `-` flag, and
  its `strftime` sends an invalid format to the invalid-parameter handler, which by default ends the process
  when an archive is written. The written date is the same; other platforms keep the upstream format. ZenKit sources contribute to the
  importer digest in `cmake/BaseFormat.cmake`.
