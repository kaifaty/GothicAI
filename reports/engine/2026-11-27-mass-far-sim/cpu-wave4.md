# CPU Wave 4: `PfxBucket`/`PfxObjects` + Vulkan hot-path (`VCommandBuffer`/`VSamplerCache`/`VPipeline`) + `npc_animation_catchup`

- **Дата:** 2026-12-04
- **Ветка:** `perf/cpu-wave4` (от `origin/main` = `908cea90d`, сразу после PR #2028)
- **Цель проекта:** миллион индивидуальных NPC при 120 FPS (8,33 мс на весь кадр), без видимых упрощений для игрока и со 100% побитовым совпадением 24-часового `npc-day-parity`.

---

## 1. Эталон перед Wave 4 (Ryzen 3950X, PR #2028)

База после PR #2028 (`.bench/perf-20261204T102105Z-87997/report.json`, 4 сцены, mean ms):

| Сцена | Active CPU (`tick+finish+encode+submit`) | `encode` (`record` / `main`) | `pfx_prepare` | `tick` (`world_logic`) | `finish_step` (`parallel_animation` / `catchup`) | `submit` |
|---|---:|---:|---:|---:|---:|---:|
| `market` | 2.570 ms | 1.100 (0.635 / 0.479) | 0.074 ms | 0.966 (0.753) | 0.440 (0.355 / 0.045) | 0.063 ms |
| `market-walk` | 2.545 ms | 1.031 (0.532 / 0.508) | 0.111 ms | 0.948 (0.735) | 0.511 (0.415 / 0.037) | 0.054 ms |
| `forest` | 2.311 ms | 0.992 (0.628 / 0.392) | 0.013 ms | 0.801 (0.642) | 0.461 (0.360 / 0.038) | 0.057 ms |
| `combat` | 2.147 ms | 0.854 (0.501 / 0.369) | 0.036 ms | 0.852 (0.665) | 0.396 (0.345 / 0.037) | 0.045 ms |

Исходная база до серии оптимизаций (`.bench/perf-20261203T083255Z-95104/report.json`): active CPU `market` 3.734 ms, `market-walk` 3.632 ms, `forest` 3.433 ms, `combat` 3.445 ms.

После 9 волн (PR #2012–#2028) крупнейшей оставшейся CPU-зоной стал **`encode` (`0.854–1.100 ms`, ~42% всего active CPU)**:
- `encode_record`: `0.501–0.635 ms` (`encode_post` `0.093–0.134`, `encode_water` `0.075–0.118`, `gbuffer_record` `0.082–0.100`, `encode_shadows` `0.054–0.063`, `lighting_prep` `0.050–0.060`).
- `encode_main`: `0.369–0.508 ms` (`pfx_prepare` `0.013–0.111`, `lights_tick` `0.053–0.055`, `pfx_tick` `0.031–0.083`, `storage_commit` `0.035–0.044`, `clusters_commit` `0.036–0.048`).
- В `finish_step` остался лишний скан `npc_animation_catchup` (`0.037–0.045 ms`).

---

## 2. Причины в коде и разбор раунда 1 → раунда 2

1. **`PfxBucket::preFrameUpdate` и `PfxObjects::preFrameUpdate` (`pfxbucket.cpp`, `pfxobjects.cpp`, `lightgroup.cpp`):**
   - `PfxBucket::preFrameUpdate` сравнивал `cpuBytes != ssbo.byteSize()` и пересоздавал `VkBuffer`/`MTLBuffer` при любом ±1 изменении числа частиц, потому что `drawCommon` брал число инстансов из `itm.pfxGpu.byteSize()/sizeof(PfxState)` (при этом `pfx.vert` индексирует буфер только по `gl_InstanceIndex` и никогда не вызывает `.length()`). Хранение `Draw::count` + монотонный рост `Upload`-буферов степенями двойки (от 256 Б) и `updateAsync` устраняет реаллокации на главном потоке.
   - В раунде 2 дополнительно обнаружено, что в `PfxObjects::preFrameUpdate` на каждом кадре копировался весь ~600-байтный `Material` (`pb.d.mat = i.decl.visMaterial`, включая `std::vector<const Texture2d*> frames`) и безусловно выполнялся двойной атомарный refcount (`DSharedPtr` + `std::shared_ptr<PayloadAccounting>`) через `Texture2d::shared()` для всех `tex`, `trl` и `frames[k]` (и для `LightGroup::pubCookie`). Замена `PubDraw::mat` на `Material::AlphaFunc alpha` + `uint64_t texAniFPSInv` и проверка `Texture2d::sharesImpl()` снимают лишние копирования и атомики при неизменном потоковом хендле.

2. **Vulkan hot-path (`vcommandbuffer.cpp`, `vsamplercache.cpp`, `vpipeline.cpp`):**
   - `VCommandBuffer::setPipeline` / `setComputePipeline` сбрасывали `boundDrawPipeline = VK_NULL_HANDLE` и всегда выставляли `dirtyGraphics |= px.layout.active`, а `implSetUniforms` проверял `boundDrawPipeline != VK_NULL_HANDLE && boundDrawLayout == pLay` (всегда `false` после `setPipeline`), полностью отключая дельта-кэш `VK_KHR_push_descriptor` при смене пайплайна с тем же `VkPipelineLayout`.
   - `vkBeginCommandBuffer` во всех ~35–40 чанках кадра (`begin`, `barrier`, `newChunk`) передавал `flags = 0` вместо `VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT`.
   - `drawIndexed` / `drawIndexedIndirect` вызывали `vkCmdBindIndexBuffer` без кэширования `(curIbo, curIboCls)`.
   - `VPipeline::instance()` брал `SpinLock syncInst` на каждое переключение пайплайна — добавлен lock-free inline-кэш `fastDr[4]` (`std::atomic<uint32_t> fastDrCount`, acquire/release).
   - `VSamplerCache::implGet()` брал `SpinLock sync` и сканировал `std::vector<Entry> chunks` на каждый не-дефолтный сэмплер (>90% биндов). **Важный вывод раунда 1 → раунда 2:** прямой 1024-слотовый массив `directTable` (8 КБ прямо внутри `VDevice`) ухудшил локальность кэша `VDevice` в `market` (`encode_record +7.4%`), тогда как компактный lock-free кэш на 32 слота (`std::array<uint16_t, 32> fastKeys` в одной 64-байтной кэш-линии + `fastVals[32]`) перевернул результат в чистый выигрыш по всем 4 сценам (`encode_record −2.4%..−10.1%`).

3. **`WorldObjects::catchUpAnimation` и `AnimationLod::View::sameView` (`worldobjects.cpp`, `worldobjects_walk.cpp`, `animationlod.cpp`):**
   - `needBodyScan` проверял `!animLodPinned.empty()`, хотя закреплённые дальние звери редко имеют `bodySuspended()`. Теперь `markPinned` выставляет `bodyCheckDirty = true` только при `n.bodySuspended()`.
   - Кроме того, в раунде 2 выяснилось, что `AnimationLod::View::sameView` сравнивал `shadowDir == other.shadowDir` побитово, тогда как `wview->mainLight().dir()` слегка смещается на каждом тике солнца (~`1e-6` рад/кадр), сбрасывая `bodyCheckView` и `latePoseView` каждый кадр. Допуск `(shadowDir - other.shadowDir).quadLength() < 1e-6f` (<1,2 см на 12 м тени) удерживает кэш стабильным на неподвижной камере и периодически обновляет его при реальном движении солнца.

---

## 3. Состав изменений

- `OpenGothic/lib/Tempest/Engine/graphics/texture2d.h`: `Texture2d::sharesImpl(const Texture2d&)`.
- `OpenGothic/common/graphics/pfx/pfxbucket.{h,cpp}`, `pfxobjects.cpp`: `Draw::count`, степенной рост `Upload`-SSBO + `updateAsync`, лёгкий `PubDraw` (`alpha` + `texAniFPSInv`) и пропуск `shared()` через `sharesImpl()`.
- `OpenGothic/common/graphics/lightgroup.cpp`: `sharesImpl()` для `pubCookie`.
- `OpenGothic/lib/Tempest/Engine/gapi/vulkan/vcommandbuffer.{h,cpp}`: `VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT`, рабочий дельта-кэш `VK_KHR_push_descriptor` при совпадении `VkPipelineLayout`, кэш `(curIbo, curIboCls)`.
- `OpenGothic/lib/Tempest/Engine/gapi/vulkan/vsamplercache.{h,cpp}`: компактный 32-слотовый lock-free кэш `fastKeys`/`fastVals` (1 кэш-линия для ключей) + быстрый путь `tex->isFilterable`.
- `OpenGothic/lib/Tempest/Engine/gapi/vulkan/vpipeline.{h,cpp}`: lock-free inline-кэш `fastDr[4]` в `VPipeline::instance()` с освобождением в `cleanup()`.
- `OpenGothic/common/world/worldobjects_walk.cpp`, `worldobjects.cpp`, `animationlod.cpp`: точечный `bodyCheckDirty` в `pinAnimationLodTargets()`, снятие `!animLodPinned.empty()` из `needBodyScan`, допуск `1e-6f` по `shadowDir` в `AnimationLod::View::sameView`.

---

## 4. Способ приёмки

- Сборка macOS (`Gothic2Notr`, `engine-platform-link`, `engine-rpg-link` и все 7 C++-контрактов) + прохождение всех 7 контрактов.
- Стражи репозитория: `engine_layers.py check --base origin/main`, `debt.py check --base origin/main`, `check.py run --all`.
- **100% побитовый 24h `npc-day-parity`** (`scripts/bench.sh npc-day-parity` + `cmp` против `.bench/npc-day-parity-20261204-101958/{npc-day.csv,npc-day-events.csv}`).
- **A/B замер на Ryzen 3950X** (`BENCH_HOST=ryzen scripts/perf.sh market market-walk forest combat`) против PR #2028 (`.bench/perf-20261204T102105Z-87997/report.json`) и исходной базы (`.bench/perf-20261203T083255Z-95104/report.json`).

---

## 5. Результаты замеров

### Контракты и стражи
- macOS сборка (`Gothic2Notr`, `engine-platform-link`, `engine-rpg-link`, все 7 контрактов): **OK**, 0 новых предупреждений.
- Все 7 C++-контрактов (`gothic-workers-test`, `gothic-anim-tail-test`, `gothic-physics-contract`, `gothic-archery-contract`, `gothic-render-rig-test`, `gothic-cloth-contract`, `gothic-instance-storage-contract`): **PASS**.
- `engine_layers.py check --base origin/main` и `debt.py check --base origin/main`: **PASS** (`0` новых нарушений, техдолг не вырос).
- `check.py run --all`: **21 passed**.

### 24h headless `npc-day-parity` (`dev-ubuntu`)
- Прогон `.bench/npc-day-parity-20261204-142527`: **187 s** (против 191 s в PR #2028 и 205 s до Wave 3).
- `cmp` против эталона PR #2028 (`.bench/npc-day-parity-20261204-101958`): **100% BIT-EXACT MATCH** (`304 318` строк `npc-day.csv` + `12 265` строк `npc-day-events.csv`).

### Ryzen 3950X + RTX 3080 (`perf-20261204T112544Z-91379` vs PR #2028 `perf-20261204T102105Z-87997`)

| Сцена | Active CPU (vs #2028 / vs orig) | `encode` | `encode_record` | `encode_main` | `encode_post` | `npc_animation_catchup` | Frame p99 (vs #2028) | `draw_calls` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `market` | **2.441 ms** (**−5.0%** / **−34.6%**) | 1.100 → **1.047** (**−4.8%**) | 0.635 → **0.590** (**−7.0%**) | 0.479 → **0.466** (**−2.8%**) | 0.129 → **0.117** (**−9.3%**) | 0.045 → **0.040** (**−11.3%**) | 9.63 → **6.69 ms** | 104.3 → 104.3 |
| `market-walk` | **2.452 ms** (**−3.7%** / **−32.5%**) | 1.031 → **0.987** (**−4.3%**) | 0.532 → **0.504** (**−5.4%**) | 0.508 → **0.489** (**−3.6%**) | 0.094 → **0.091** (**−3.0%**) | 0.037 → **0.035** (**−6.7%**) | 10.03 → **6.40 ms** | 104.1 → 104.1 |
| `forest` | **2.262 ms** (**−2.2%** / **−34.1%**) | 0.992 → **0.934** (**−5.9%**) | 0.628 → **0.565** (**−10.1%**) | 0.392 → **0.386** (**−1.4%**) | 0.134 → **0.108** (**−19.7%**) | 0.038 → 0.039 (+2.3%) | 10.01 → **6.15 ms** | 95.5 → 95.5 |
| `combat` | 2.170 ms (+1.1% / **−37.0%**) | 0.854 → 0.854 (0.0%) | 0.501 → **0.489** (**−2.4%**) | 0.369 → 0.373 (+1.2%) | 0.093 → **0.092** (**−1.6%**) | 0.037 → **0.036** (**−1.9%**) | 10.43 → **5.35 ms** | 95.0 → 94.2 |

Итог: `encode_record` ускорен на всех 4 сценах (**−2.4%..−10.1%**), `encode` — до **−5.9%**, суммарный active CPU снижен до **−5.0%** к PR #2028 и до **−32.5%..−37.0%** к исходной базе серии, p99 времени кадра на всех 4 сценах держится в пределах **5.35–6.69 ms** (с запасом к бюджету 8.33 ms для 120 FPS) при нулевых визуальных упрощениях и 100% побитовом паритете 24-часового прогона.
