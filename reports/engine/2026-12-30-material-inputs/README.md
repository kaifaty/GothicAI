# Material inputs and pipeline demand (#3306)

## Decision

Keep the existing package index. Collect logical material names while preparing geometry and resolve DDS files through the winning package at runtime. A second serialized index would leave the texture reads and GPU work intact. Reconsider if a larger material library makes table construction or repeated lookup expensive on the target hardware.

## Method

The control used `dc2584bb5` and the candidate used the implementation from `4af9b767c`. Both Linux Vulkan runs used the same temporary counters, deterministic seed 73013, noon and seven colour, normal and ORM triples from the installation. The route first visits `NW_CITY_MERCHANT_TRADE_04`, moves to the harbour at (5391, 320, -5822) and `NW_FOREST_PATH_16`, then returns to the market. Each view waits ten seconds of simulation and drains streaming before capture. Cold means the first visit in a fresh process. The filesystem cache was left intact.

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

Uniqueness uses `Material::operator==` within each albedo identity at draw bucket publication. The three index builds took 0.424 ms in the control and 0.227 ms in the candidate. Of 779 initial records eligible for a reduced mip chain at startup and 30 on the first market visit, zero started at full resolution. Eligibility requires an unpinned texture with a coarser mip available and a positive initial skip during tail loading. Small or pinned textures can start full. The return still made texture requests but performed no DDS reads, archive lookups or initial uploads.

## Candidate observations

| Measurement | Startup | First market | Return |
| --- | ---: | ---: | ---: |
| Index builds | 3 | 0 | 0 |
| Map lookups / matches | 6,891 / 49 | 3,117 / 125 | 97 / 1 |
| Lookup self time, ms | 6.257 | 7.910 | 0.041 |
| Material constructors / self time, ms | 2,619 / 19.749 | 3,179 / 17.972 | 125 / 0.701 |
| Static publications / inclusive ms | 840 / 61.425 | 123 / 10.781 | 0 / 0 |
| Base / package texture requests | 10,808 / 147 | 4,174 / 375 | 608 / 3 |
| DDS calls / accumulated ms | 1,014 / 412.241 | 163 / 131.532 | 0 / 0 |
| Archive calls / accumulated ms | 824 / 32.261 | 32 / 2.926 | 0 / 0 |
| RSS, MiB | 1,168.03 | 1,348.46 | 1,423.01 |
| Live textures, bytes | 71,632,556 | 104,687,580 | 107,505,628 |
| Cumulative unique materials | 584 | 874 | 878 |

The first market sample includes work that can finish during startup. Across both segments each build constructed 5,798 materials, made 10,008 lookups with 174 matches, and issued 14,982 base and 522 package texture requests. The candidate recorded more lookup self time, including lock waits. The comparison gives no evidence of a lookup speedup. It supports keeping one package index because its construction cost is small and the return does no indexing or texture I/O. Both builds had the same reduced-mip coverage, live texture bytes and final material count.

## Matched views

Each row compares the two builds at the same camera and simulation tick, at 640 × 480. The exact RGBA check flagged three frames for inspection. Alpha matched everywhere.

| View | Pixels changed | Largest channel delta out of 255 | Mean absolute RGB delta |
| --- | ---: | ---: | ---: |
| Market | 14 | 3 | 0.000023 |
| Harbour | 891 | 2 | 0.001047 |
| Forest | 0 | 0 | 0 |
| Market return | 37 | 3 | 0.000053 |

Review of paired images and the amplified difference showed no visible change in timber and stone colour, normal direction, highlights, leaf cutouts, translucent effects or shadow edges. The forest image matched exactly. Only two pixels across the four views differed by more than two code values. This checks the final shaded image, without isolating individual G-buffer attachments.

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

Both runs produced identical key and feature sets. The 73 keys are distinct from the 25 draw bucket feature tuples. The latter combine alpha, normal and ORM presence, flags and extra flags. For example, the ordinary mapped solid bucket used flags `0x71` and both maps. It shared a pipeline with plain solid geometry. No two-sided, bough, six-way particle or own-water pipeline key appeared in this sample. Keep the existing runtime path for other content and devices.
