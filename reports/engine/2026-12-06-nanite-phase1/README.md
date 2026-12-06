# Фаза 1: фундамент памяти и масштаба Nanite

Дата: 2026-12-06
План: [`docs/nanite-geometry-plan.md`](../../../docs/nanite-geometry-plan.md)
База: [`reports/engine/2026-12-06-nanite-phase0/README.md`](../2026-12-06-nanite-phase0/README.md) (PR #2086)

- **Цель игры (архитектурная):** 120 FPS (`8,33 мс` полный кадр) при 1 000 000 индивидуальных NPC, `0` видимых упрощений, `100 %` побитовый паритет симуляции.
- **Подсистемные бюджеты Фазы 1 (RTX 3080, `2560×1440`, Vulkan):** `RT Proxy BLAS ≤ 96 МиБ`, сжатие геометрии `≥ 4×`, `ClusterPagePool 256–512 МиБ` с 0 OOM/дыр, GPU `Cluster BVH ≤ 0,35 мс` p99.

---

## Шаг 1.1 — RT Fallback Proxy BLAS

### Реализация
1. **Детерминированный водонепроницаемый выбор прокси-среза (`ClusterLod::selectProxyCut`):**
   - Добавлен в [`OpenGothic/common/graphics/mesh/clusterlod.h`](../../../OpenGothic/common/graphics/mesh/clusterlod.h) и [`clusterlod.cpp`](../../../OpenGothic/common/graphics/mesh/clusterlod.cpp).
   - Ищет минимальный порог ошибки `T` по монотонным переходам `Group::errorCm` (бинарный поиск, `targetRatio = 5 %`, `minErrorCm = 8 см`, `maxErrorCm = +∞` для достижения верхнего валидного среза DAG, `minTriangles = 128`), сохраняя все открытые границы, неразрывность швов материалов и заблокированные группы ткани/альфа-теста (`blockedGroups`).
   - Почему `maxErrorCm = +∞`: в `.wcb` v6 ландшафта (`0_0.wcb` на `g16`) `Group::errorCm` включает веса цвета вершин и UV-швов (`медиана = 410,5 см`), поэтому порог `64 см` оставлял `89,4 %` треугольников, тогда как верхний валидный срез DAG (где `ClusterLod::build` уже жёстко гарантирует границы и контуры) сокращает `180 773 → 25 657` треуг. (`7,05×`).
2. **4-корзинная смежная раскладка без дублирования буферов (`PackedMesh`):**
   - В [`packedmesh.h`](../../../OpenGothic/common/graphics/mesh/submesh/packedmesh.h) и [`packedmesh.cpp`](../../../OpenGothic/common/graphics/mesh/submesh/packedmesh.cpp) кластеры каждого подмеша раскладываются в порядке `[L0 && !proxy] [L0 && proxy] [!L0 && proxy] [!L0 && !proxy]`.
   - И префикс L0 (`[iboOffset, +clusterL0Length)` для `TexelDensity`, `LandscapeSeamField` и отката `OPENGOTHIC_RT_PROXY_BLAS=0`), и прокси-срез (`[rtProxyOffset, +rtProxyLength)`) остаются строго смежными без единого лишнего байта VBO/IBO.
   - Подключено в [`staticmesh.cpp`](../../../OpenGothic/common/graphics/mesh/submesh/staticmesh.cpp) и [`landscape.cpp`](../../../OpenGothic/common/graphics/mesh/landscape.cpp) под флагом [`rtproxyblas.h`](../../../OpenGothic/common/graphics/rtproxyblas.h) (`OPENGOTHIC_RT_PROXY_BLAS=0|1`, `[INTERNAL] rtProxyBlas=0|1`, по умолчанию `1`; автоматически отключается при `OPENGOTHIC_CLUSTER_LOD_PX=0`, если не задан явно `=1`).
3. **Попутное исправление `chunkOverrideDir` в [`worldbase.cpp`](../../../OpenGothic/common/worldbase.cpp):**
   - При любом непустом `OPENGOTHIC_CONTENT` без правок ландшафта (например `empty-content` или vob-only контент `content-highpoly-clod`) `Resources::worldOverrideDir` возвращал несуществующий `<content>/worlds/NEWWORLD`, и `cookedIndexPath` молча отключал `chunks.wci`, `.wcb` v6, `fartiles.wft` и `collision.wcol`. Теперь `chunkOverrideDir` передаётся только при наличии `chunks.wci` или переопределённых файлов чанков.

### Замеры (`ryzen-win`, RTX 3080, `2560×1440` Vulkan)

| Сценарий | Вариант | `RtScene BLAS` (total / `land` / `.clod`) | `RT tris` peak | `nvidia-smi` peak | `GI` (mean / p95) | `GPU total` (mean / p95 / p99) |
|---|---|---:|---:|---:|---:|---:|
| `highpoly-84m` (`.clod`) | Фаза 0 (`proxy=0`, L0) | `539,9` / `59,1` / `480,8` MiB | `89,70M` | `5 847` MiB | `1,302 / 1,934` мс | `14,109 / 15,531 / 15,768` мс |
| `highpoly-84m` (`.clod`) | **Шаг 1.1 (`proxy=1`)** | **`86,7`** / `55,3` / **`31,4`** MiB (**`6,23×`** / **`15,3×`**) | **`8,93M`** (**`10,0×`**) | **`5 404` MiB (`−443`)** | `1,314 / 1,953` мс | `14,093 / 15,670 / 15,898` мс |
| `g16` (`streaming-flythrough`) | Фаза 0 (stitched, без `.wcb`) | `596,4` / `502,6` / — MiB | `41,50M` | `4 855` MiB | `2,028 / 2,966` мс | `8,332 / 10,338 / 13,283` мс |
| `g16` (`streaming-flythrough`) | Cooked `.wcb` + `fartiles`, `proxy=0` | `433,1` / `350,1` / — MiB | `39,07M` | `4 887` MiB | `1,940 / 2,851` мс | `7,938 / 9,886 / 12,861` мс |
| `g16` (`streaming-flythrough`) | **Cooked `.wcb` + `fartiles`, `proxy=1`** | **`274,6`** / **`188,3`** / — MiB (**`2,17×`** к Фазе 0) | `36,69M` | **`4 639` MiB (`−248`)** | **`1,875 / 2,641` мс** (`−0,21` p95) | **`7,925 / 9,872 / 12,900`** мс |

### Проверка качества GI и отражений (`streaming-shots.bench`, `g16` `proxy=0` vs `proxy=1`)

| Ракурс (`2560×1440`) | `MAE` (/255) | `p99` (/255) | Знаковое смещение яркости | Пикселей `> 10/255` |
|---|---:|---:|---:|---:|
| `perf-market.png` | **`0,1751`** | `1,00` | `+0,0115` | `0,001 %` |
| `perf-harbour.png` | **`0,3459`** | `3,00` | `+0,0262` | `0,000 %` |
| `perf-island.png` | `0,6894` | `11,00` | — | — |
| `perf-market-teleport.png` | `0,8148` | `2,00` | — | — |
| `perf-forest.png` | `2,9246` | `44,00` | `−2,0791` (темнее, без утечек) | `4,396 %` (сдвиг теней облаков/листвы за `wait 10000`) |

### Проверки Шага 1.1
- **Mac (AppleClang ARM64):** `gothic-cluster-lod-test` (включая `checkProxyCut`: водонепроницаемость, `≥ 5×` сжатие на сетке 64×64, детерминизм, `blockedGroups`, 4-корзинный инвариант, выключатель), `gothic-wcb-contract`, `gothic-wcb-source-contract`, `gothic-worldbase-contract`, `gothic-mesh-impostor-test` (`46/46`), `gothic-fartiles-contract`, `gothic-island-content-test` (`42 588` проверок на Metal), `gothic-island-program-test` (`835` проверок), `scripts/engine_layers.py`, `scripts/debt.py check`, `scripts/check.py plan/run`.
- **Windows (`ryzen-win`, MSVC x64):** сборка `Gothic2Notr.exe` + `gothic-cluster-lod-test.exe` (включая `engine-platform-link` и `engine-rpg-link`), все 1440p прогоны `exit=0`.
- **Linux (`dev-ubuntu`, GCC x64):** суточный прогон `npc-day-parity` (`exit=0`) — `npc-day.csv` и `npc-day-events.csv` побитово идентичны эталону (`cmp` exit 0).
- **Локальные артефакты (вне git):** `.bench-out/nanite-phase1-1/`, `.bench/npc-day-parity-20261206-213342/`.
