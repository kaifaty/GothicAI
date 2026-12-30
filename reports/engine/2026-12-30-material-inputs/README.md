# Material inputs and pipeline demand (#3306)

## Decision

Keep the existing package index. Collect logical material names while preparing geometry and resolve DDS files through the winning package at runtime. A second serialized index would leave the texture reads and GPU work intact. Reconsider if a larger material library makes table construction or repeated lookup expensive on the target hardware.

## Method

The control used `dc2584bb5`. The Linux Vulkan control used the same temporary counters, deterministic seed 73013, noon and seven colour, normal and ORM triples from the installation. The route first visits `NW_CITY_MERCHANT_TRADE_04`, moves to the harbour at (5391, 320, -5822) and `NW_FOREST_PATH_16`, then returns to the market. Each view waits ten seconds of simulation and drains streaming before capture. Cold means the first visit in a fresh process. The filesystem cache was left intact.

The counters split `Material` construction and `Resources::loadMaterialMaps` from nested texture work. The separate publication timer covers `StaticMesh::initSubMeshes`. DDS and archive counts are calls to `decodeBaseTexture` and `archivedTail`, including asynchronous work and unsuccessful attempts. They do not measure physical disk reads. Texture requests include cache hits. RSS and live texture bytes are end-of-segment samples. The probe retains material copies for counting. Durations are accumulated across calls and workers and can overlap. Shared functional runs cannot establish a frame-time or memory improvement.

## Control observations

| Measurement | Startup | First market | Return |
| --- | ---: | ---: | ---: |
| Index builds | 3 | 0 | 0 |
| Map lookups / matches | 6,852 / 48 | 3,156 / 126 | 97 / 1 |
| Lookup self time, ms | 4.853 | 2.218 | 0.023 |
| Material constructors / self time, ms | 2,580 / 85.209 | 3,218 / 19.593 | 125 / 0.534 |
| Static publications / inclusive ms | 840 / 82.764 | 123 / 12.479 | 0 / 0 |
| Base / package texture requests | 10,770 / 144 | 4,212 / 378 | 608 / 3 |
| DDS calls / accumulated ms | 1,014 / 423.952 | 163 / 168.627 | 0 / 0 |
| Archive calls / accumulated ms | 824 / 89.004 | 32 / 5.161 | 0 / 0 |
| RSS, MiB | 1,204.55 | 1,424.15 | 1,483.39 |
| Live textures, bytes | 71,632,556 | 104,687,580 | 107,505,628 |
| Cumulative unique materials | 581 | 874 | 878 |

Uniqueness uses `Material::operator==` within each albedo identity at draw bucket publication. The three index builds at startup took 0.424 ms in total. Of 779 initial records eligible for a reduced mip chain at startup and 30 on the first market visit, zero started at full resolution. Eligibility requires an unpinned texture with a coarser mip available and a positive initial skip during tail loading. Small or pinned textures can start full. The return still made texture requests but performed no DDS reads, archive lookups or initial uploads.

## Pipeline inputs for 21.8

The following groups describe the distinct keys requested through `Shaders::materialPipeline` during the route. Static draws normalize to Movable. A full set contains Depth, Shadow, Vsm, Main, HistoryGBuffer, HistoryDepth and HistoryDepthVerify. The count measures requested pipeline variants even if a command is later culled. Use these as observed inputs, without expanding to combinations absent from the capture.

| Alpha | Draw type | Options | Passes | Keys |
| --- | --- | --- | --- | ---: |
| Solid | Animated, Morph, Movable | bindless | Full | 21 |
| Solid | Landscape | bindless, trivial | Full | 7 |
| Solid | Movable | none | Full | 7 |
| AlphaTest | Animated, Landscape, Morph, Movable | bindless | Full | 28 |
| Transparent | Landscape | bindless with and without waterfallDepth | Main | 2 |
| Transparent | Movable | with and without bindless | Main | 2 |
| Transparent | Pfx | none | Main | 1 |
| AdditiveLight | Movable | bindless | Main | 1 |
| AdditiveLight | Pfx | none | Main | 1 |
| Ghost | Pfx | none | Main | 1 |
| Multiply2 | Movable | bindless | Main | 1 |
| Water | Landscape | bindless | Main | 1 |

The 73 keys are distinct from the 25 draw bucket feature tuples. The latter combine alpha, normal and ORM presence, flags and extra flags. For example, the ordinary mapped solid bucket used flags `0x71` and both maps. It shared a pipeline with plain solid geometry. No two-sided, bough, six-way particle or own-water pipeline key appeared in this sample. Keep the existing runtime path for other content and devices.
