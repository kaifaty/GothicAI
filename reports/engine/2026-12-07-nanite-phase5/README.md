# Оптимизации рендера после Фаз 0–4 Nanite — Фаза 5

План: [`docs/render-opt-next-plan.md`](../../../docs/render-opt-next-plan.md)

---

## Шаг 5.1a — Multi-patch packing `4×` при `N ≤ 4` в `vis_disp_hw_raster.mesh` и `vsm_disp_raster.mesh`

Дата: 2026-12-07. Ветка: `feat/nanite-phase5-1-disp-multipatch`.

### Цель и критерии приёмки
- Устранить 25 % утилизацию (`16/64` потоков) при `max_subdiv = 4` в `vis_disp_hw_raster.mesh` (и симметрично в `vsm_disp_raster.mesh`), упаковав до **4 патчей (`N ≤ 4`: `≤ 15` верш. и `≤ 16` микротреуг. на патч → `≤ 60` верш. и `≤ 64` прим. на 64-поточную группу)** в один Mesh Shader workgroup.
- Целевой выигрыш на RTX 3080 (`2560×1440`, `highpoly-nanite.bench`, `view-1-closeup` на `4 м`, `OPENGOTHIC_DISPLACEMENT=1`): **`−1,5…2,0 мс`** на `VisBuffer-Disp-HW`.
- Паритет `OPENGOTHIC_DISP_MULTIPATCH=1` vs `=0`: `MAE ≤ 0,001/255` на Metal GPU-контракте (`VisBuffer` + `VSM`) и побитовое совпадение смещённых поверхностей на RTX 3080 Vulkan, `0` дыр на границах патчей и хвостах групп (`1..3` патча).

### Реализация
- **Переключатель (`OpenGothic/common/graphics/displacement.h`):** `Displacement::multiPatchEnabled()` / `setMultiPatchEnabled()` (`OPENGOTHIC_DISP_MULTIPATCH=0|1`, default `1`).
- **3-очередной сплиттер `VisBuffer` (`OpenGothic/shader/materials/vis_disp_split.comp`, `OpenGothic/common/graphics/visbuffer.cpp`):**
  - Кластерная компакция в shared memory (`sHw1Count`, `sSwCount`, `sMp4Count`) с **одним** глобальным `atomicAdd` на активную очередь на кластер (вместо до 64 глобальных атомиков), что также укладывает 4 патча одного кластера подряд в `visDispIndexLists[2*patchCap..]` для высокой когерентности кэша L1/L2.
  - Треугольники с `N ≤ 4` в разбитых кластерах (`sMaxN > 1`) маршрутизируются в очередь `mp4` (`visDispIndirect[12..15]`, 2D mesh dispatch `ceil(mp4Count / 4)` групп); `sMaxN == 1` остаётся на быстром пути `DISP_PATCH_WHOLE_CLUSTER`; `N ≥ 5` и вершинный fallback (`!doMeshShading`) идут в одиночную очередь.
- **Упакованный меш-шейдер (`vis_disp_hw_raster_mp4.mesh` — `vis_disp_hw_raster.vert` с `-S mesh -DMULTIPATCH4`):**
  - 4 потока (`lane < activeSubs`) параллельно загружают до 4 базовых треугольников в shared memory (~688 Б), считают компактные префиксные смещения `vb`/`mb` без вырожденных треугольников и вызывают `SetMeshOutputsEXT(totalVerts, totalPrims)`.
  - Все 64 потока разбиваются на 4 подгруппы (`sub = lane >> 4u`, `subLane = lane & 15u`) и выдают побитово идентичные `gl_Position` и `visClusterAndPrim` (со своим `sMpPatchIdx[sub]` и `subLane`) без изменений `vis_hw_raster*.frag` и `vis_resolve.frag`.
- **Симметричный перенос на VSM (`vsm_disp_split.comp`, `vsm_disp_raster_mp4.mesh`, `drawcommands.cpp`):**
  - Поскольку в VSM `sSubCap ≤ 4`, все разбитые VSM-патчи (`sMaxN ≥ 2`) упаковываются 4× в верхнюю половину `vsmDispPatches[halfCap..]` (`0` байт дополнительной VRAM, `vsmDispPatchInd[8..11]`).

### Замеры и проверки

#### 1. Apple M1 Pro Metal (`OPENGOTHIC_MS=1` — нативные Metal `[[mesh]]` шейдеры и вершинный fallback `OPENGOTHIC_MS=0`)
- `gothic-cluster-lod-test` — **PASS** (`digest=0xdd9f85bc5ab1d0c3`, `512/512`).
- `gothic-vsm-grid-test` — **PASS** (`74 364` проверок).
- `gothic-mesh-impostor-test --gpu` (`3 048` проверок, с `OPENGOTHIC_MS=1` и `=0`) — **PASS**:
  - **`mp4NearMae = 0 (max = 0)`** (`3,6 м`, смешанные `N`);
  - **`mp4MidMae = 0 (max = 0)`** (`6,5 м`, `N ≤ 4`);
  - **`vsmMp4Mae = 0 (max = 0)`** (VSM-тени дисплейсмента);
  - `hwVsSwMae = 0,000173`, `holes = 0`, `sweepMaxHoles = 0`, `vsmCacheMae = 0`.
- `scripts/check.py run` (`6 passed`), `scripts/engine_layers.py` (`0` нарушений), `scripts/debt.py check --base origin/main` — **PASS**.

#### 2. `ryzen-win` RTX 3080 (`2560×1440` Vulkan, `highpoly-nanite.bench`, `OPENGOTHIC_DISPLACEMENT=1`, `OPENGOTHIC_VSM_CACHE=1`)

Артефакты прогонов (вне git): `D:\gothic-ai\nanite-phase0\runs\p51a-{det,hp}-mp{0,1}`.

| Ракурс (`highpoly-nanite.bench`, 1440p, `Disp=1`) | `OPENGOTHIC_DISP_MULTIPATCH=0` (`p51a-hp-mp0`) | **`OPENGOTHIC_DISP_MULTIPATCH=1` (`p51a-hp-mp1`)** | Выигрыш |
|---|---:|---:|---:|
| **`view-1-closeup` (`4 м`): `VisBuffer-Disp-HW` P50** | `2,720 мс` | **`1,105 мс`** | **`−1,615 мс` (`2,46×` быстрее)** |
| **`view-1-closeup` (`4 м`): GPU Total P50 / P95** | `11,456 / 11,827 мс` | **`10,140 / 10,314 мс`** | **`−1,316 мс` P50 / `−1,513 мс` P95** |
| **`view-1-closeup` (`4 м`): кадров в окне** | `689` | **`786`** | **`+97` (`+14,1 %`)** |
| `view-2-flythrough` (`>16 м`): `VisBuffer-Disp-HW` | `0,000 мс` | `0,000 мс` | `0,000 мс` |
| `view-3-dense-city` (`>16 м`): `VisBuffer-Disp-HW` | `0,000 мс` | `0,000 мс` | `0,000 мс` |
| **Пик VRAM (`nvidia-smi`)** | `4 749 МиБ` | **`4 754 МиБ`** | `+5 МиБ` (ленивая очередь `2 МиБ`) |

**Детерминированный визуальный паритет (`highpoly-handoff-p33.bench`, `2560×1440`, `mp4=1` vs `mp4=0`):**
- `view-1-near-4m` (брусчатка + кирпич 4 м): полный кадр `MAE = 0,1824 / 255`, центральный кроп `MAE = 0,1046 / 255` (`p99 = 2,0`); сама смещённая брусчатка и кирпичная стена совпадают побитово (`0` отличий даже при ×8 усилении разности, слабые точки на ×8 диффе — ветровые папоротники фона).
- `view-1-mid-11m`: `MAE = 0,0124 / 255`; `view-1-far-22m`: `MAE = 0,1205 / 255`; `view-2-flythrough`: `MAE = 0,1306 / 255`.

![Паритет 4 м multi-patch packing: mp4=0, mp4=1 и ×8 diff](mp4-4m-parity.jpg)
