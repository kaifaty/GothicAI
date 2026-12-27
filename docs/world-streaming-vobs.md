# Streaming VOB visuals and sounds

## Objects in two regions

When the [paired pass](world-streaming.md#how-it-works-now) is active, [World](../OpenGothic/common/world/world.cpp) registers both sets of objects before finalizing movable bodies and placed items. [WorldRegions](../OpenGothic/common/worldbase.cpp) reads the adjacent `scene.json` and entity catalogue and applies the local layers. Placement keys retain their source world. The loader translates absolute positions, bounds and mover tracks into the starting world's frame. Models use the same chunk manager as local objects, including cells beyond the starting landscape. Collision follows the hero's physics window.

In rendered regional play, the [component queue](../OpenGothic/common/world/componentstream.cpp) serves both catalogues under one budget. The source world in each placement key selects the catalogue. A read retains that catalogue until completion, so identical cell numbers and row indices in the two worlds remain independent. Neighbouring one-shot sounds use the translated position and the same world prefix as the triggers that activate them. The world data contract checks these bindings across save and load.

Logical objects, animation state and shared mesh resources stay in memory. An open door keeps its state when the renderer drops its draw instances. Component streaming also covers the meshes of gates and other movers in both regions. The [paired pass](../reports/engine/2026-10-seamless-world/README.md#regional-stage-6) also links NPCs and their waynets. [Regional triggers](../reports/engine/2026-10-seamless-world/README.md#regional-stage-7) address their own switches and movers. Ambient sound and room classification still belong to the starting world.

Use the [stage 5 checks](../reports/engine/2026-10-seamless-world/README.md#regional-stage-5) for both starting worlds. Start a fresh game with the paired content or load a save made with the same pair. Existing single-region saves keep their original layout.

## Sound cache

[SoundFx](../OpenGothic/common/sound/soundfx.cpp) keeps stable effect descriptors and variant names. Scripted effects and raw WAV effects share one least recently used cache per game instance. It retains up to 16 MiB of decoded PCM and 256 files. Larger samples bypass it. A selected sample and the audio device retain their own references until use finishes. Descriptor metadata, playing sounds, music and direct speech loads are outside the limit. Evicted samples reload synchronously on selection without another random draw.

The limit applies independently of lazy VOB loading and physics streaming. It has no runtime switch. Check eviction and sample lifetime with `gothic-modkit-assets-contract`. With `OPENGOTHIC_LOADPROBE=1`, `[sound-cache]` reports retained PCM bytes, the high water mark and eviction counts at shutdown.

## VOB sounds

[WorldSound](../OpenGothic/common/world/worldsound.cpp) keeps effect names until the listener reaches the source radius plus 20 m. [SoundFx](../OpenGothic/common/sound/soundfx.cpp) enumerates the scripted variants in playback order. [Resources](../OpenGothic/common/resources_media.cpp) reads the base files and verifies their sizes and SHA-256 digests in one background job. It schedules up to 2 MiB of indexed files for one effect at a time, outside the PCM cache. A new job replaces unused results. External providers and content overrides keep priority. The game thread still resolves overrides, decodes samples and chooses which variant to play.

Playback starts within the radius plus 8 m. A pending read preserves activation and leaves both load slots available to audible sources. Up to two effects can finish loading per tick, including daytime alternatives. Teleporting into range can require waiting for a matching read or loading synchronously. Missing definitions, files beyond the prefetch budget and failed reads use normal resolution. Direct dialogue and global sounds keep their existing paths. Save data is unchanged.

Set `OPENGOTHIC_LAZY_VOB_SOUNDS=0` to load effects in `addSound`. Check variant consumption, external overrides and corruption with `gothic-basecontent-contract`. In `OPENGOTHIC_FRAME_PROFILE`, `vob_sound_load_*` includes readiness checks, scheduling and cache hits on the game thread. The call count includes retries. See the [Khorinis measurements](../reports/engine/2026-12-18-physics-streaming/stage-9.md#звуки-vob-и-пики-времени-кадра).

The separate [component audio profile](../reports/engine/2026-12-20-world-components/stage-4.md) uses the same distance bands. Its PCM storage is scoped to nearby sources. The legacy switch above controls only the original game path.

## Visuals and Metal uploads

See the [streaming overview](world-streaming.md#how-it-works-now).

- **Visual residency.** [WorldView::VisualStreaming](../OpenGothic/common/graphics/worldview_visuals.cpp) groups static models, decals, items and interactive objects by 64 m cells. It submits publication and release to the world's component queue. Near work takes priority on arrival. Far work resumes across frames. Outside cells release texture demand and can retain hidden instances within the geometry budget. Camera and physics demand stay independent.
- **Moving items and interactions.** `ObjVisual::setObjMatrix` moves the registration with the item. Pickup unregisters it. A hidden interactive object keeps its logical pose and slots, so the view returns with the current animation and attachment transforms. The `gothic-mesh-gltf-test` contract covers these transitions with the same queue as gameplay.
- **Checks.** `streaming wait` includes visible objects. The probe and `streaming.csv` keep their existing counter names. Compare `streaming-shots` with and without `OPENGOTHIC_STREAMING=0` for the whole world. The built-in benchmark loads resident visuals.

- **Initial loading of buffers and textures Metal (5b/5s):** VBO/IBO/SSBO data and textures from Pixmap to private memory send staging copy without waiting CPU. Command buffer keeps staging and target resource; the copy is immediately commuted to the draw/compute/RT and readback. Uncompleted staging buffers and initial textures are limited to the total 128 MIB: before a new download with a shortage of budget, we wait for the completion of the oldest ones; single resource over the limit is allowed without other copies. `onSubmit/onFinish` counting copies, destruction of the world/device awaits `waitIdle`. `OPENGOTHIC_METAL_SYNC_UPLOAD=1` returns waiting for each initial copy of the buffer and texture on the same binar; `OPENGOTHIC_METAL_SYNC_TEXTURE_UPLOAD=1` returns the wait for only textures to measure their contribution separately. `uploadReady()`  true returns the initial texture: order is guaranteed by the main queue.  `update` and CPU-readback are still waiting. The individual texture queue does not change. Packs are not put off to keep all consumers order without new points flush.
