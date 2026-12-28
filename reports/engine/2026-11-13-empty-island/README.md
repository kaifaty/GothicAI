# "Empty Island: a"plan of action 8

Plan of step 8. User 2026-11-13 said to start with 8.1; 8.1–8.7  2026-11-14 (8.5 frames taken), all four decisions taken; the result of taking the step 8 - below, in the section "Acceptance of the step 8".  8 [layering](../2026-11-10-engine-layers/README.md#workflow) step: assemble and run the program on one platform, without the Gothic layer. Study — 2026-11-13, `main` `b89d19b2e`.

## Summary

- **Goal.**  `engine-island` is built from a platform and its own small code. She opens the window and paints the island in our formats. The hero's capsule on Jolt walks and jumps around the island, the camera follows it. The sun, spot lights and loading pieces of earth work. The program runs on a machine where there is no Gothic installation or its base.
- **Code readiness high.** Capsule with steps and slope limit is already in the platform (`CollisionWorld::VirtualCharacter`). `WorldView` it is built on one border, without `World`. `Resources` no base, `DynamicWorld` works without a host. Lacking frame loop windows, service plugs, and content source without a database.
- **The main gap is the assembly.** All layers are assembled into a single `Jivat` static library using a common file template. Therefore, inclusions are considered by the census, and references to symbols during the layout are not checked by anyone. The island must be connected to a library that has only a platform, and the linker shows what it lacks.
- **Jobs - 7 tasks**, approximately 2–4 of the day of work of the performers if the Ryzen queue is free.

## How other projects solve this

- **OpenMW**  Morrowind [play-pattern](https://openmw.readthedocs.io/en/stable/reference/modding/openmw-game-template.html) is an empty island without its assets. The trap described in [step-note 0](../2026-11-10-engine-layers/README.md#how-other-projects-solve-this): demos dropped when Morrowind files were removed from the machine. So accepting is starting without the original, not reading the code.
- **Unreal** divides the engine into modules, each has an announced list of dependencies. The build tool gives the module a path to include only the declared dependencies, so the excess inclusion is simply not compiled. The trap is a backup loophole, like allowed circular dependencies: they accumulate, and the boundary blurs.
- **Godot** separating servers (render, physics) from the scene tree. The server receives simple descriptors and data, and does not know about the nodes of the scene. Our analogue is `WorldView` and `DynamicWorld`, which receive mixes, lights and bodies, not `World` and the like `Npc`.
- **lacos**, "Large-Scale C++ Software Design" (1996), it "offers leveling". Physical dependencies are checked in the layout, and each level is collected and tested only with levels below. Census of inclusions - approximation; proof-composition.

## What the engine can do now

Code parsing — 2026-11-13. Main statements are checked by line.

| Part part | Without a layer of Gothic now | What's missing |
|---|---|---|
| Window, device, frame cycle | plugged | `MainWindow` gothic. You need your own frame cycle: frame chain, barriers, `Resources::resetRecycled`, `Renderer::draw` (about 60 lines). |
| `Renderer`, stage-drawing | plugged | We need facilities `GameServices`, `Settings` and `Shaders`.  `renderer.cpp` 's connection to `InventoryMenu` and `VideoWidget` Gothic shot in 8.3: interface draws `ui/gameframe.*`. |
| `WorldView(границы, небо)`, static smudges, lights | plugged | A mess without texture is not silently drawn.  `lightSourceCm` and `flicker` lights with 8.3 function in the platform (`graphics/voblight.*`). |
| Mesh glTF | yes | `loadGltfMesh` or `meshes.json` in `JIVAT_CONTENT`. Only GLB without skins is supported. |
| Textures | plugged | Images built into glTF are not readable: texture is searched for by the name of the material (`JIVAT_TEXTURES`, `materials.json`).  `DEFAULT.TGA` is in the base, without a base it is not. |
| Loading the earth in pieces | plugged |  `world.json` + `chunks/*.glb` format with `extras.gothic` materials is written only by the converter.  `writeWorldChunks` is already a writer, `mesh_gltf_test` has an example. |
| `DynamicWorld` | yes, without a master | Collision is not loaded with pieces: all the mesh at once (for the island enough). |
| Hero capsule | yes | `createVirtualCharacter` and `VirtualCharacter::move`. Vertical speed (jump, fall) is now considered `MoveAlgo` from RPG, the island needs its own. |
| Camera | plugged | Capsule implements `CameraTarget` (10 methods), modes - constant table `CameraPresets` (13 methods). |
| Sky, sun, time of day | plugged | Time comes from `GameServices::worldTime`. Without its textures, the sky is black. The way of the sun is sewn in `sky.cpp`. |
| Shaders | yes | They are assembled and sewn into the library. |
| Sound | yes |  8.4 `Resources(Device&, Audio::Off)` does not open `SoundDevice`; DirectMusic creates Gothic at the first request for music. |
| Skeletons, animations | no | The index of models is built only inside `loadBase()`. The island is not needed: the hero is a capsule. |
| Library from platform only | yes | S #1327 platform files are collected in `engine-platform` by `LAYER_RULES`; `engine-platform-link` it is completely integrated with empty `main`, and `Gothic2Notr` depends on it `gothic-body-runner`. |

**Platform layout holes** — symbols of the upper layers, without which the platform will not be assembled.  8.2 Census from 2026-11-13, `origin/main` `491f45236`: `scripts/engine_link_census.py` by object files collected `Gothic2Notr`. Mac  Linux gave the same 35 references to the 32 character in 8 files. Ways from `Jivat/common/`.

| Platform file | What's on top | Where determined | Layer |
|---|---|---|---|
| `graphics/renderer.cpp` | `InventoryMenu::isOpen`, `InventoryMenu::draw`, `VideoWidget::isActive` — only overloading `draw` with interface | `ui/inventorymenu.cpp`, `ui/videowidget.cpp` | Gothic |
| `graphics/mesh/animationsolver.cpp` | `Interactive::animNpc` | `world/objects/interactive.cpp` | RPG |
| `graphics/mesh/pose.cpp` | animation event for NPC: `NpcLogicalState::eventFired` and log check `NpcLogicAudit::enabled` | `world/npclogicalstate.cpp` | RPG |
| `graphics/lightgroup.cpp` | world-light: `VobLayer::lightSourceCm`, `VobLayer::flicker` | `world/voblayer.cpp` | RPG |
| `graphics/pfx/pfxbucket.cpp` | nested emitter (`ppsCreateEm`): constructor and destructor `PfxEmitter`, `setActive`, `setLooped`, `setPosition` | `world/objects/pfxemitter.cpp` | RPG |
| `resources.cpp` | world-loading: `VobLayer::readTree` | `world/voblayer.cpp` | RPG |
| `resources.cpp` | DirectMusic: constructor `load` | `dmusic/directmusic.cpp` | Gothic |
| `resources.cpp` | line library (OU): `OutputUnits::readLibrary`, `sortedBlocks`, index search `Index::findHost`, `findVfs`, `path` | `outputunits.cpp` | Gothic |
| `resources_base.cpp` | loading `tryWorldData`; base-indices `OutputUnits::readIndex`, `ProgramData::readIndex` | `worldbase.cpp`, `outputunits.cpp`, `programdata.cpp` | Gothic |
| `resources_base.cpp` | passport: `BaseImport::readIdentity`, `runtimeArchives`, `sha256` | `baseidentity.cpp` | import |
| `basestore.cpp` | passport and base reconciliation: `BaseImport::identify` and `snapshot` (two overloads each), `matches`, `readIdentity`, `runtimeArchives`, `sha256` | `baseidentity.cpp` | import |

The result by layers: RPG — 11 characters, Gothic - 13,  8 (11 links: `readIdentity`, `runtimeArchives` and `sha256` need two files). By files: `basestore.cpp` and `resources.cpp` - by 8, `resources_base.cpp` — 6, `pfxbucket.cpp` — 5, `renderer.cpp` — 3, `lightgroup.cpp` and `pose.cpp`, by 2, `animationsolver.cpp` — 1. The rest of the 145 platform files on Mac (144 on Linux) do not take anything from the top.

Weak copies do not interfere: if the symbol is defined in the platform and above (built-in function, template instance), it is not a hole. Account verified with the linker: platform objects, third-party libraries from the same assembly line  `main` is given in ld64 on Mac and GNU ld on Linux is exactly these 32 undefined characters.

**Third-party platform libraries** (Mac / Linux, symbolism; in brackets - platform files):
- Tempest — 190 / 192, almost all graphics, sound and resources files (102 / 97 files);
- Jolt — 130 / 132, 15 file `physics/`;
-  `GothicShaders` — 398, only `graphics/shaders.cpp`;
- Recast 26 and Detour 29 - only `physics/navmesh.cpp`;
- dmusic — 15: `musicnative.c` (11) and `resources.cpp` (4);
- miniz — 14: `savearchive.cpp` (12), `resources.cpp` and `videodata.cpp` (by 1).

The platform does not need ixwebsocket (AI bridge), as well as png, zlib, openal, minivorbis, squish, typefaces and spirv-cross (They pull themselves Tempest) and dmusic-tsf (sucks dmusic). System (libc++/libstdc++, libc, frameworks) remained 367 characters on Mac and 359 on Linux.

**Mac and Linux.** The holes matched files and symbols. Other differences in the section of third-party libraries and file account:
-  Mac on one file platform larger (153 vs. 152) — `utils/installdetect.mm`, it is collected only on the Internet Apple. He doesn't need anything from above Tempest — `TextCodec::toUtf16`;
- `uint64_t` on Mac — `unsigned long long`, on Linux — `unsigned long`.  `Log::write`, `BodyManager::LockRead` and the like are the same characters under different names;
- Clang  GCC and embedded functions and virtual function tables are different. Therefore, Linux takes from Tempest and Jolt to 1–2 characters more in multiple files (`vtable for Tempest::MemReader`, `Pixmap(Pixmap&&)`, `SphereShape::GetWorldSpaceBounds`) and Mac — `vtable for JPH::ConstraintSettings`;
- in Mac, weak copies of `std::bad_function_call` from libc++ lie in Tempest and spirv-cross-glsl, and the 14 files of the platform find there. In Linux, this symbol is defined in libstdc++ and is considered a system character. The script labels characters like "weak copies only" (2 on Mac), so spirv-cross-glsl on Mac is listed as a library with weak copies, not a true dependency.

**Comparison with the previous estimate** (code-reading, `main` `b89d19b2e`):
- *Confirmed* `renderer.cpp` (the same three methods) `animationsolver.cpp`, `pose.cpp`, `lightgroup.cpp`eh `resources.cpp` — `VobLayer::readTree` and DirectMusic. `tryWorldData`  `resources_base.cpp` is the part of `Resources` that is put into a separate file. The estimation put it on `resources.cpp`.
- *No more* was a line `phoenix_compat`.  8.1 has a rule that classifies `game/compatibility/phoenix` as a platform, so `get_total_aabb` and `pack_softskin_mesh` are now defined in the platform itself.
- *Wasn't in the guise:*
  - `NpcLogicAudit::enabled`  `pose.cpp` – Check the log in two lines from `eventFired`, same header `world/npclogicalstate.h`. Closes with you `eventFired`.
  - `PfxEmitter` in `pfxbucket.cpp`. The estimate found the inclusion of `pfxemitter.h` superfluous (only `friend`), but the basket of particles itself creates nested emitters (`new PfxEmitter(parent, decl.ppsCreateEm)`). 8.1 I have already noticed this and moved the inclusion in `pfxbucket.h`.
  - `OutputUnits` and `ProgramData` in `resources.cpp` and `resources_base.cpp`. These files are in `gothic-base-runtime` next to the platform files, and the estimate considered this library to be part of the platform.  `outputunits` and `programdata` are related to Gothic. The violation was also visible in the inclusions (`resources.h` and `contentcensus.cpp` include `outputunits.h` and `programdata.h`). But `contentcensus.cpp` only takes types from them, so it doesn't have holes.
  - `BaseImport::*` from `baseidentity.cpp` (the import layer) to `basestore.cpp` and `resources_base.cpp`. The estimate noted `baseimport.h` as a violation of inclusions: "data only needs types.". Census shows that base selection and verification are also called base passport functions. `baseidentity.cpp` — baseprint input, like `baseimport.h`, so its transfer is waiting for the same editing window.
- Incorporation violations without holes of layout: `musicdata.h`, `audiodata.h`, `videodata.h`, `basestore.h` ( `baseimport.h` types and other types `dmusic/`), `contentcensus.cpp`, `graphics/mesh/animation.cpp` (`interactive.h`). They in 8.3 will be enough to edit the inclusions or transfer types.
- V `gothic-base-runtime` Current 20 platform files, not 12. After the scoring, `worldchunk*` was added and `physics/worldcloth*`. In addition to these, there is one import file (`baseidentity`) and seven Gothic files (`programdata`, `outputunits`, three `dmusic/*runtime`, `dmusic/hydra`, `dmusic/soundfont`).

**Platform inclusion violations – 43 in 20 nodes.** Half of them are getting cheap edits:
- `common/gothicglb` (9) included in the GLB format is our own, the rule is vainly attributed to Gothic;
- `constants.h` (5) mixes Gothic constants (guilds, talents) with engine enumerations `BodyState`, `WeaponState`, `WalkBit`, `AaPreset`, `GiMethod`;
- `world/chunkresidency` (4) — pure logic without dependencies, it only got into RPG along the way;
- `game/compatibility/phoenix` (2) — two pure functions over `asset::` types, it only got to Gothic on the way;
- `game/gametime.h`  `worldview.cpp` is not used in the;
- `world/objects/pfxemitter.h`  `pfxobjects.h` is only required for `friend class PfxEmitter;`, inclusion is unnecessary.

`baseimport.h` (4 inclusion) is not included in 8.1. Data is only required from it types `Identity`, `RuntimeArchive` and `Files`.  `baseimport.h`, `musicdata.h` and `gothicglb.h` are the inputs of the base print (`cmake/BaseFormat.cmake`). Any edits in them reassemble all the bases. Therefore, the removal of types is waiting for the nearest edit of the format, which already changes the imprint.

## Workflow

Each task is a separate PR with a pre- and post-census census. Performers - according to the rules of routing. The window, scene, light and sky code – working on the view, it does Opus, review — Claude.

1. **8.1. Cheap inclusion cuts - done.** Performer - Codex, refactoring.
   - Rules: `common/gothicglb`, `common/world/chunkresidency` and `common/game/compatibility/phoenix` are all platform. Files are not transferred or changed, so the base print is the same.
   - Engine listings from `constants.h` go to the platform header, and `constants.h` includes it. So the top layers don't change.
   - Excessive inclusions of `gametime.h` in `worldview.cpp` and `pfxemitter.h` in `pfxobjects.h` are gone.

   Ready when the violations of the 43 → platform around 21 and all targets that include the modified headers are collected. Behavior does not change (transfer without editing the code, the values of the transfers are the same), so the parity of benches is not needed - according to the `AGENTS.md` rule on code transfer.

    2026-11-13 score against `origin/main` `fb9e88a25`: 43 → 22,  174 → 152, `vm_transitive` platform and `foreign_definitions` — 0. Instead 21 left 22: `pfxbucket.h` really use `PfxEmitter`So the right switch moved there from `pfxobjects.h`;  `gothicglb` rule removes one violation RPG (128 → 127). Six listings and four operators were transferred to `engineconstants.h` verbatim, the base fingerprint inputs did not change. `Gothic2Notr`, `gothic-body-runner`, `content-convert` collected on Ryzen via `gq quick` (4 stream, 4 GiB) and on Mac, both guards are green; `check.py run` — 12 passed the test.  Mac assembled 16 from 19 test targets with direct or transitive inclusions of these headers: `gothic-base-store-contract` after adding direct inclusion `daedalus/script.h` is going, no launch required. The remaining three Vulkan targets are not linked in the standard Metal configuration Mac; these failures are reproduced on pure `origin/main` and existed before 8.1. `engine_layers.py check` gives one new warning about the postponed inclusion of `pfxbucket.h → pfxemitter.h`: 158 → 152 by the current script, 174 → 168 by a copy of the script from the database that does not see the new rules. New `pfxbucket.h → pfxemitter.h` Warning: The Same Addiction Moved Where It Is Needed; received in the review, removed in 8.3. Parity benches didn't start.
2. **8.2. Census layout - done 2026-11-13.** Performer: Claude (pool), review — Codex.
   - **Approach.** `scripts/engine_link_census.py <папка сборки>` take away Ninja the same objects that are assembled in `Gothic2Notr` (`ninja -t query` by the target and its archives, without ordinal dependencies,)and compares them with the source codes on the `ninja -t compdb`. Source in `Jivat/` outside of `lib/` and build folder – our code, layer on `layer_of`; the rest are third-party libraries. Symbols read `nm` (Mac `nm -m`, Linux — ELF), weak definitions are considered definitions. A hole is an indefinite symbol of a platform object that is defined only by our code of another layer. Conclusion – table, results on files and layers and third-party libraries; `--json` gives. Tests — `scripts/tests/test_engine_link_census.py`.
   - **Why the way has changed.** The plan proposed to build a `engine-platform` library over `LAYER_RULES` and transfer 12 files from the platform to it `gothic-base-runtime`. But `gothic-base-runtime` is set in `cmake/BaseImport.cmake`, and this is the baseprint input (`cmake/BaseFormat.cmake`): any edit in it reassembles all the databases. Also, until the holes are closed, the separate static platform library and `Jivat` link to each other. GNU ld it depends on the order of the libraries, and such a collection is fragile. Therefore, the census goes on the object files of the already collected game, without editing the build, and the platform library and the mandatory layout check move to the end of the game 8.3.
   - **Outcome** (`origin/main` `491f45236`): 35 links to the 32 character in 8 files from 153 to Mac and 152 to Linux. Of these, RPG — 11 characters, Gothic - 13, import — 8. Mac and Linux matched; ld64  GNU ld on platforms with third-party libraries is called the same 32 characters. The table of estimates confirmed 5 lines, one (`phoenix_compat`) removed in 8.1. New lines four: `NpcLogicAudit`, `PfxEmitter`, `OutputUnits`/`ProgramData`, `BaseImport` (examination - under the table of holes). The script works with 7–12 on Mac (903 object) and about 1,3 s to Ryzen with 8 streams (904 object).
3. **8.3. Close the layout holes and remaining inclusions – made by 2026-11-13, except for the base print inputs.** Performers – Codex and Claude (pool), refactoring.
   - Overload `draw` with the interface transfer from `Renderer` to Gothic: the Gothic window draws a scene, then its interface.
   - `animNpc`  `eventFired` goes beyond the platform interfaces, as in the 4 steps and 6.
   - Clean `VobLayer` light features move to platform.
   - World Download (`readTree`, `tryWorldData`) comes out of `Resources` to free RPG and Gothic features as `loadBaseProgram` in step 3.

   - New holes in the 8.2 census are also closing here: `NpcLogicAudit::enabled`, along with `eventFired`, `PfxEmitter`, in nested particle emitters line library and database indexes (`OutputUnits`, `ProgramData`) in `Resources`, passport base (`BaseImport` from `baseidentity.cpp`) in `basestore.cpp` and `resources_base.cpp`. `baseidentity.cpp` — the input of the base print, so its transfer is waiting for editing the format.

   Ready when the 0 platform has no breaches and `scripts/engine_link_census.py` finds no holes.

   Only then is the `engine-platform` library collected from the platform files, and its layout becomes a mandatory check  `engine-platform-link` connects the entire library (`-force_load`, `--whole-archive`, `/WHOLEARCHIVE`), `Gothic2Notr` and `gothic-body-runner` depend on it as a guardian. `gothic-base-runtime` this does not change: from the static archive, only the necessary objects are pulled up. The census should show that none of them are from the top layers. Do 8.3 three such facilities were needed `baseidentity`, `programdata` and `outputunits`; after 8.3, only `baseidentity`.

   **Outcome 2026-11-13** (`origin/main` `35de807b7`). Four PR transfers without behavior change and one associated repair:
   - #1300 — interface shot drawn by Gothic (`ui/gameframe.*`, `Renderer::drawScene`). Animation Events for Logic NPC pass through `Pose::LogicEventObserver`interactive `AnimationSolver` through `AnimationInteractive`. Layer light recordings, `lightSourceCm` and `flicker` moved into `graphics/voblight.*`. Minus 6 inclusions and 8 characters.
   - #1297 — `PfxSlot` (`graphics/pfx/pfxslot.*`): the particle basket holds the nested emitters without `PfxEmitter`. Minus 1 inclusion and 5 characters.
   - #1298 — hook `GameBaseContent` base-step. Program indices and line keeps `BaseScripts` in Gothic, census gets neutral `ImportedSource`. Consumption of 4 inclusion and 7 characters.
   - #1305 —  `common/worldbase` → RPG: There is no Gothic rule. `loadWorld`  `vobtrees.d` overlays become free functions RPG. Minus 3 inclusion and 2 symbol.
   - #1301 — single-assembly `storygraph` not assembled after #1288Because of this e2e on Ryzen fell branch-wise. The list of sources is now in the `cmake/BaseRuntime.cmake`.

   Checks: parity of the day NPC with the log of logic coincided byte (#1300). Test environments `smoke` with the census (#1298, #1305) and `destruction-fireball` basket-counter (#1297) coincided with `main`. e2e `m0` passed Ryzen, `svm_lines` - on Mac.  `gothic-vob-layer-test` added default light checks and `flicker` branches: without them, the test did not catch the breakdown of transferred functions.

   Census of inclusions: the platform 22 → 8, total 152 → 138; `vm_transitive` and `foreign_definitions` — 0. Census of the layout on Linux: 32 → 10 characters (35 → 13 links) 8 → 3 file. The hole in RPG is no more, in Gothic there is only one hole left DirectMusic.

   All that remains is that it requires editing the base print inputs, and the music:
   -  `musicdata.h` → `baseimport.h` and three headers `dmusic/`; `audiodata.h`, `basestore.h`, `videodata.h` → `baseimport.h`;
   -  8 passport symbols (`BaseImport::*` from `baseidentity.cpp`) in `basestore.cpp` and `resources_base.cpp`;
   - DirectMusic  `resources.cpp`: one inclusion and 2 character is a task 8.4.

    `engine-platform` library and `engine-platform-link` mandatory verification are not yet available. First, the database passport and `baseimport.h` types must move to the platform’s title, and this is a new base import on each machine – the user’s decision 4.

   **Editing the base print — #1312, 2026-11-13** (4 user "solution: Yes, now").  `BaseImport` types and passport functions announced in the new header of the `common/baseidentity.h` platform, the `common/baseidentity` rule → platform: the file reads only the installation folder and `base.json`, ZenKit and Gothic do not know.  `baseimport.h` Remains Import Functions. The Dx8 music codec (`encodeDx8`, `decodeDx8*`) moved from `musicdata.*` to Gothic, to `common/dmusic/musicrecord.*`, with the same names.  `musicdata.h` no longer includes `dmusic/`, and the 8.4 task will not have to touch the fingerprint inputs.
   - The main base print has changed (`cd97d8ff…` → `5d3d86f2…`), the video parts – too: `videodata.h` includes a new header.
   - The contents of the base have not changed. Two databases from the same installation, collected by `main` and a branch on Ryzen, matched all 37 349 content files over SHA-256 (3,04 GB). The difference is only `fingerprint` and `format_sha256` fields in `base.json`.
   - Census of inclusions: 8 → 2, Gothic 3 → 1. Census: 10 → 5 characters, 3 → 1 file.
   - Checks: builds of the game, converter and `storygraph` on Ryzen and Mac, four base contracts on the new base (music 107 sources, 605 waves and all samples)matched, `smoke` booth with census, e2e `m0` on Ryzen.

   All that is left is DirectMusic in `resources.cpp`: inclusion of `dmusic/directmusic.h` and `dmusic/musicrecord.h`, 5 characters (designer and `load` in `Dx8::DirectMusic`, three characters `decodeDx8*`). That's the task 8.4. There are no holes after that, and then the library is assembled `engine-platform`.

   **The platform library #1327, 2026-11-13after 8.4.** `cmake/EnginePlatform.cmake` divides the previous `Jivat` source list by `LAYER_RULES` in the same parsing as the guard. Platform files go to static `engine-platform`, `Jivat` connects it. Each file is compiled once: there are as many objects as there are on the `main` (914 on Mac, 916 on Ryzen).
   -  `engine-platform` Dependencies – Explicit List: Third-Party Libraries and Two Mixed Base Libraries. The top layer library drops the setting.
   - `engine-platform-link` — empty `main`, all `engine-platform` (`-force_load`, `--whole-archive`, `/WHOLEARCHIVE`). Undefined symbol – a layout error. The layout map (`cmake/EnginePlatformMap.cmake`) checks that only platform objects are included from `gothic-base-runtime` and `gothic-video-runtime`. In the first step measurement, they were 23. On MSVC public-speaker `/MAP` loading lines of objects are checked `/VERBOSE` (see journal #1324 below).
   - Substitution – the platform’s reference to RPG and `ProgramData::readIndex` – drops the `Gothic2Notr` build on Mac and Ryzen.  `smoke` test bench with census and e2e `m0` matched with `main`.
   - Without `scripts/`, the `Jivat/` build is in the same library as before, with a warning. On the way, it was fixed: on `main`, such a build was not configured, because two test targets required a new model `content-convert`.
   -  [#1331](https://github.com/kaifaty/GothicAI/issues/1331) debt: Body samples match the hash of one `libJivat.a` and do not see platform edits.
4. **8.4. Resources without base and without sound - done 2026-11-13.** Performers- Codex (music) and Claude on Opus (sound, texture, test).
   - `Resources(Device&)` flag-shoot. The game's sound includes the island - no.
   - DirectMusic it is created at the first request of music or moves to Gothic along with the music titles.
   - The texture is built in code if `DEFAULT.TGA` is not found. With the base, Gothic takes the old.

   Ready when a test without a base and without a `Gothic` object draws a glTF mesh with texture PNG. Now, the example in `mesh_gltf_test` is still creating `Gothic` for singles.

   **Outcome.**
   - #1320 —  Dx8 provider moved to Gothic (`common/dmusic/dxmusicsource.*`). `Resources::readDxMusic` gives bytes of records on catalogs that Gothic transmits. `DirectMusic` the first query is created and recreated with the new generation `Resources` (`Resources::generation()`), as it was previously dying with it. The Dx8 music in the game coincided with the `main`. The 0 platform has inclusion violations and 0 layout holes on Linux and Mac.
   - #1322 — `Resources(Device&, Audio)`: the default sound is open, `Audio::Off` does not open it. `Resources::loadDefaultTexture()` takes `DEFAULT.TGA` from the base, and without the base – a gray 64×64 chessboard in the code.  `gothic-platform-draw-test` test without base, sound and `Gothic` draws a glTF mesh: green PNG and chess in place of material without texture. Passes on Ryzen (Vulkan) and Mac (Metal). The service plugs are `tests/platform_services.h`, they will take 8.6. Photo — [platform-draw-frame.png](platform-draw-frame.png).
   - Test found fall: `WorldView` without a single fire denoted an empty pointer on the buffer of lights in the aisle VSM. Fixed in the constructor `WorldView`; there are always lights in the game, so it didn’t show up there.
5. **8.5. Content of the island.** The artist is Claude himself, this is a work of the species. Generator in code, without binary files in git:
   - land of the island 6×6 pieces on 64 m - beach, hill, stream;
   - several static glTF objects – stones, canopy;
   - procedural textures of sand, grass and stone;
   - the textures of the sky under the expected names.

   Earth is written via `writeWorldChunks` into our chunk format. The generator starts at assembly and writes to the folder of the assembly. Ready when `readWorldChunks` reads the result and a couple of shots from above are taken by eye.

   Note before work - a standard with numbers, traps that the engine and acceptance know how: [island-content.md](island-content.md).

   **Outcome.**
   - #1341.  `island-content` (`island/content/`, `island` layer, platform only allowed) writes an island in the `<сборка>/island/`. It is launched by the `island-data` target, which is not included in the `ALL`. The generator runs 1,7 with Ryzen, two runs give the same bytes, binary files in git no.
   - **island:** 36 chunks, 309 thousand triangles, grid pitch 1 m.
     - Land 288 m across.
     - Beach by water 2,1–2,4°, top 30,3 m.
     -  147 m stream with steepest section 7,1 %; the bed doesn't go up anywhere.
     - From the top to the entire dry beach you can walk down the slope to 35°.
   - **Materials:** six materials of land and water with DXT maps and `antitile`. Four more boulders and awning in GLB, sky, sun and moon.
   - **Test `gothic-island-content-test`:** without a base and `Gothic` checks the note and takes three frames — [top-up](island-shots/island-top.png), [joint](island-shots/island-junction.png), [beachside](island-shots/island-beach.png). Passes on Ryzen (Vulkan) and Mac (Metal).
   - **Answers to note gaps:**
     - sky and water are painted without `Gothic`;
     - the color of the tops does not affect the ground;
     - the capsule has no slope limit: the angle comes from `MoveAlgo`, the island (8.6) needs its own.
   - In the initial test, the fog ray went underground, so on the view with 290 m had to shift the near plane. After [#1342](https://github.com/kaifaty/GothicAI/issues/1342), the test uses a full-time camera for all three frames.
   - **Weaknesses of the species** (my eye):
     - rock belt on the hill - flat sickle;
     - water in the stream is almost not visible, the bed reads like a paved path;
     - hill flat-cone.
   - **Acceptance:** user received the island on three frames 2026-11-14 ("Accept"). Weaknesses of the species remain as they are: for the test island, they do not interfere with the.
6. **8.6. Programme programme.** Artist: Claude on Opus, Review Claude.  `Jivat/island/` folder, `island` layer, it is only allowed platform. In the program:
   - `main`, frame-cycle;
   - `IslandServices : GameServices` clockwise;
   -  `CameraTarget` capsule on `VirtualCharacter` with its vertical speed and jump;
   -  `CameraPresets` constant table, WASD input, mouse and space;
   - earth and Texture Loading Cycle (7 calls as in the `World::updateLandscape`);
   - sun, 2 point lights, objects through `addStaticView`.

    `engine-island` target is only matched with `engine-platform`, Tempest, Jolt and shaders. Ready when the Mac window opens and the capsule walks and jumps.

   **Outcome.**
   - #1350, `main` `f078b99bf`. The program lies in the `island/program/` layer `island`. Goal `engine-island` enter `ALL` on Linux and Mac depending `island-data`. On MSVC, it is outside `ALL` until it is collected by the issue assembly (debt #1349).
   - 2026-11-15, #1349: `engine-island` included in `ALL` and on MSVC; `scripts/build-engine.ps1` it is clearly putting it and `engine-platform-link` together with the game. The NPC/object generator no longer refers to the missing optional regular expression group: arrays and scalars are treated separately with the previous result.  MSVC card checker remains off until #1324; no Windows island launch required.
   - 2026-11-15, #1349,  MSVC compilation: `copyField` scalar overload excludes arrays so as not to argue with array overload; index Jolt use `JPH::uint`eh `savearchive.cpp` clearly `<stdexcept>`. Copying order, physics and format of saves do not change.
   - 2026-11-15, #1324:  MSVC check is enabled for both purposes.  CMake 3.20 wrapper captures `/VERBOSE` in `<target>-<config>.map.link.log`; the capture is placed directly on `link.exe` until it is filtered to its successful output in `cmake -E vs_link_exe`, keeping the manifest command CMake. Only lines are checked `Loaded`including objects without surviving public symbols `/OPT:REF` and `/OPT:ICF`. Source, `/MAP` limitations and general classifier are described in [layer-document](../2026-11-10-engine-layers/README.md#how-it-works-now). Synthetic checks on both targets and stdout/stderr capture in the existing `test_engine_layer_guard.py`; native Windows-acceptance is performed by a separate release run.
   - 2026-11-15, #1324, native MSVC 14.44: [run-through 43744732687](https://github.com/kaifaty/GothicAI/actions/runs/43744732687) the `/VERBOSE:LIB` flag was found to be incorrect: both targets were aligned, but the magazine contained only `Searching`, without `Found` and `Loaded`, so the check rejected it. Full on `/VERBOSE`; the existing capture test now runs the real `engine_link_map_check` function via Ninja with a simulated linker that only gives downloads when the full flag is in place.
   - 2026-11-15, #1324, revue F2/F3: the path of a single-configuration journal Ninja/Makefiles cross-step `CMAKE_BUILD_TYPE`without the expression of the generator in `RULE_LAUNCH_LINK`; wrapper and `POST_BUILD` read the same way. Visual Studio other unsupported generators retain configuration and layout, and only card check is disabled with warning configure.
   - 2026-11-15, #1324, output capture: [run-through 43748543869](https://github.com/kaifaty/GothicAI/actions/runs/43748543869) with full `/VERBOSE` completed linking again, but after `link.exe` command, the journal did not contain its output. In [CMake `RunCommand`](https://github.com/Kitware/CMake/blob/v4.2.0/Source/cmcmd.cxx), a successful output is completely hidden in the presence of `Resource Compiler Version`, even with a high-quality output `VERBOSE=1`; local imitation of this filter reproduced the loss `Loaded`. The presence of the banner in the initial output of this Windows run is not confirmed: there are no artifacts of the journal. Therefore, the capture is transferred directly to `link.exe`, before filtering `vs_link_exe`, without changing its arguments and embedding the manifest. Acceptance – an existing Ninja test with this filter and banner, then a native Windows run with the number of objects of both targets.
   - **Back-checking #1324 on Windows, separate branch.** In `common/sha256.cpp` add `#include "programdata.h"`, at the beginning of the `Sha256::update` — `(void)ProgramData::readIndex(std::filesystem::path("debt-1324"));`. Perform `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build-engine.ps1 -BuildType Release`. Both goals must fail to verify the `gothic-base-runtime(programdata.cpp.obj) from common/programdata.cpp belongs to gothic`. If Ninja is stopped at the first target, call separately `cmake --build Jivat/build --target engine-island`.  `Jivat/build/engine-*-Release.map.link.log` should have a line `Loaded ...gothic-base-runtime.lib(...programdata.cpp.obj)`; no need to run modified programs. After inspection, remove the injection.
   - 2026-11-18, #1324,  MSVC 14.44 test and Ninja. Clean Windows assembly and packaging passed. The many objects in MSVC magazines and GNU ld maps matched completely 24 for `engine-platform-link` and 23 for `engine-island`. After the substitution, both targets explicitly rejected `programdata.cpp.obj`, specifying a layer `gothic`. Both swapping checks gave away a success mark, and the temporary step inherited the expected non-zero code of the last call CMake. [Log Windows](https://github.com/kaifaty/GothicAI/actions/runs/44272447131/job/134692170982).
   - **Component.** The program is combined with `engine-platform` and island code, without a library `Jivat`. The layout map check is made into the general `engine_link_map_check` (`cmake/EnginePlatform.cmake`): from mixed libraries, the 22 of the object enters the program, all from the platform or island.  `Gothic::inst()` call drops layout, `ProgramData::readIndex` call drops card check.
   - **What's inside.**
     - The frame cycle: two frames in flight, the time step is exactly 1/60 s, so the `--demo` track gives the same path on any machine.
     - `island::Services : GameServices`: noon, time is up.
     - Third-person camera on a permanent table `CameraPresets`.
     - capsule `island::Hero` on `VirtualCharacter` graciously 9,81 m/s² jump 0,5 m, step 1,37 m / s, run 3,45 m / s, ford to 0,8 m.
     - Land loading – the same 7 calls as in `World::updateLandscape`.
     - Canopy and 8 of boulders with static collision, 2 of fire at the canopy.
     - Flags `--data`, `--frames`, `--capture`, `--demo`, `--time`, `--size`.
     -  `JIVAT_*` variables are not required to run.
   - **Body numbers and slope limit 35°** —  `island/content/islandbody.h`, common to the program and content test.
   - **Test `gothic-island-program-test`** without a window, `Gothic` and base checks: stand on the ground, pace and running, jump, slope limit (32° and 38° ramps), ford, boulder. The world numbers are written in the test itself. Passes on Ryzen (Vulkan) and Mac (Metal).
   - **Window on Mac (M1 Pro):** median frame 8 ms, p95 9 ms, focus in 120 Hz screen. The first run compiles shaders near 45 s, the cache lies in the folder of the island.
   - **One added to the platform:** `DynamicWorld::collision()` — access to `CollisionWorld` for your capsule. Playing doesn't call him.
   - **Findings.**
     - The island's sea is not visible to `DynamicWorld::waterRay`: the water triangles from the generator look only upwards, while `waterRay` looks for the surface from below. Capsule finds water beamed from above. To swim, the water will have to be bilateral.
     - Camera of the island in fog #1342 doesn't get.
     - `Widget::resize`  Tempest does not change the system window, the frame size specifies the shooting `--size`.
   - **clip `--demo`** (13,5 s): the capsule runs from beach to hill, crosses the boundary of the pieces, turns and jumps twice on the run. My eye is moving right. The clip was sent to the user, it is not in git.
7. **8.7. Script and acceptance for Ryzen.** Performer - Codex, test bench.
   -  `--script` mode: route through 3 boundary pieces, jump, shots at three points.
   - `events.jsonl`: position, touching the ground, changing pieces, loading textures, all open files (from `contentcensus`).
   - `scripts/island.sh` runs it on Ryzen via `gq` in a clean environment: empty `HOME`, no `JIVAT_BASE*`, no path to installation.

   Ready when the run is over, no file is open outside the island folder and system paths, and the clip is shown to the user.

   **Outcome.**
   - #1353, `main` `bd9b6584c`.
     - The program received `--script` mode ( `island/scripts/route.txt`, 60 s) and a journal `--events`.
     - `scripts/island.sh` assembles the island on Ryzen and passes the route through `gq` with a window  `env -i` with empty `HOME`, no `JIVAT_BASE*`, `GOTHIC_DIR` and path to installation. Launching under way `strace -f`.
     - The verdict passes `scripts/island_check.py`. Allowed places – clear list in the code. Failure to open a file is also considered.
   - **Run:**
     - 4 boundary of pieces: one on z, three on each x;
     - near loading belt – 14 of `Far→Near` and 5 outputs `Near→Far`;
     - jump and landing, three snapshots, 9 texture downloads after start;
     - 1479 paths `strace`, **0 outside run folder, build folder and system paths**. No appeal to the installation of Gothic, base or storage.
   - **Time:** run entirely 442 s The frame under `strace` with the shooting of PNG is the median of 452 ms, but the time of the island is smooth steps, and the route does not depend on this.
   - **Substitution drops check** coded 1:
     - reading `Gothic.ini` installation;
     - cut-off track, one boundary of pieces;
     - jump-track;
     - fall-out before the first frame;
     - syntax error in the island code.
   - **Exit codes are like `ryzen.sh e2e`:** 0, 1, 75 (Ryzen busy), 76 (booth failure).  Ryzen folder and `~/gothic-ai/e2e/<worktree>/island/` lock, so `ryzen.sh clean` and cleaner clean up the island.
   - **Limitations:**
     - The state of `Outside` (full unloading of a piece) on the island is unattainable: the island of 384 m is entirely placed in `zFar` 1000 m. Walking checks the near belt, and behind it, the exact meds and mips of textures change.
     -  `ContentCensus` Census Sees Replacement of Island Materials and Mixtures, but Not Pieces of Land. The complete list of files gives `strace`.
   - **Rule of decision 2** written in `AGENTS.md`: PR, which changes platform files, runs `scripts/island.sh`.
   - **Clip of the route** (60) c sent to the user. In my eye the movement is right: the beach, the meadow, the hillside, the jump with the landing.

After 8.1, 8.4 and 8.5 are independent of 8.2 and 8.3 and can run in parallel. 8.6  8.3–8.5, 8.7 awaits 8.6.

## Step-taking 8

- **Component.** `engine-platform-link`  `engine-island` is collected only from the platform, the 0 platform has census violations. That proves the linker.
- **Launch without the original.**  Ryzen script in clean environment: no Gothic files open. Movement is taken by clip, not by stop frame.
- **No regression.** `body-watch`, `npc-day-parity`, one e2e script of `OFF` group and a pair of frames where edits touched the render.

**Step acceptance result 8** (2026-11-14, `main` `bd9b6584c`):
- **The layout, yes.**
  - `engine-platform-link` it is a complete platform with empty `main`.
  - `engine-island`  `gothic-island-program-test` is only compiled with the island’s platform and code, without a library `Jivat`. The layout map is checked at each assembly: of the mixed libraries only the platform (23 object) and the island are checked (22).
  - Includings of platform versus layers - 0, access to VM — 0, other people's definitions — 0.
- **Launching without the original - yes.** `scripts/island.sh`  Ryzen in clean environment: 1479 tracks in `strace`, none off-island and system tracks. Motion - on clips 8.6 and 8.7, clips shown to the user.
- **No regression - partially.**
  - On `main` after step 8 green `gothic-body-watch-test` (47 cases 5360 checks as after 6) step and e2e `m5b` `OFF` group on Ryzen.
  - Render footage captured the tasks that affected it: the `gothic-platform-draw-test` (8.4) and the frames of the island (8.5).
  - **`npc-day-parity` "before and after the 8"step, it was not launched.**  NPC logic is not touched by the 8 step, and transfers without changing behavior on `AGENTS.md` are accepted without bench parity. The base's footprint has also changed in 8.3 (#1312), so the "to" run needs an old base.
- **Duty of step 8:**
  - #1260 — journal assistants go through the test bench index;
  - #1331 — body samples only hash `libJivat.a`.

## Outside the box

- Its NPC and Item Records, the RPG Frame Without Gothic Is a Step 7.
- Skeletons, animations, sound, interface, menus and saves on the island.
- Loading collision pieces: the island gives `DynamicWorld` all the mesh.
- The format names remain the same: `gothic-world`, `extras.gothic`, centimeters with reflected X. Insert your version of the format in the 9 step, together with a separate library.

## User decisions

1. **The plan as a whole** — start off 8.1.
2. **So the island doesn't rot**, pattern OpenMW. I suggest:
   - `engine-island` assembled at every ordinary assembly of the engine;
   - `engine-platform-link` mandatory `Gothic2Notr`;
   -  Ryzen script – after PR, which changes platform files.

   The other option is build only, no start. - accepted by 2026-11-14 as suggested: "Yes, start. 8.6".
3. **Content.** Offering a generator in code: without binary files in git, the view is not the main thing. Another option is the island from Blender: more beautiful, but it's binary files and more work on the view. - adopted 2026-11-13: "Yes, come on, generator".
4. **Editing the base print** (after 8.3) - adopted 2026-11-13: "Yes, now", made in #1312.  `baseimport.h` (`Identity`, `RuntimeArchive`, `Files`) and passport functions from `baseidentity.cpp` are moving to the platform `musicdata.h` is no longer included `dmusic/`. All these files are fingerprint inputs (`cmake/BaseFormat.cmake`). Price – new base imports (about 3 GB) on Mac, Ryzen and in storage. The old base stays in cache under its fingerprint until it's cleaned up by a janitor. Options: do now one task or wait for the next edit of the format, which will change the imprint. Without this edit, the `engine-platform` library won’t be able to assemble without the top layers.

## Gaps

- The layout census (8.2) is based on Mac assemblies and Linux. Windows it has its own `#ifdef` and MSVC, and PR does not collect it.
- `CommandLine` when creating a system (`InstallDetect`). Falls without installation when reading the code was not found, but you need to check the launch.
-  Windows (`/WHOLEARCHIVE`) flags will only be checked by the release assembly: PR is not collected.
- Third-party links – by memory, with no new source verification other than OpenMW from the step note 0.
