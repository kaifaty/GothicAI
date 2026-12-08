# CPU Wave 11: Инкрементальный `VCommandBuffer::handleSync`, быстрые пути `ResourceState`, побитовый SIMD в `slerp` и оптимизация `PfxObjects`/`PfxBucket`

- Дата: 2026-12-05
- Ветка: `perf/cpu-wave11` (от `origin/main` `9bd21918d`, после PR #2046 / CPU Wave 10, PR #2035, PR #2044 и PR #2047)
- Эталон 24-часового паритета (`dev-ubuntu`, headless): `.bench/npc-day-parity-20261204-101958/{npc-day.csv,npc-day-events.csv}`
- Прогоны на Ryzen RTX 3080:
  - `.bench/perf-20261205T052545Z-38549` (r1: с экспериментальным `hsum4Exact` в `mixWeightedNonZero` и порогом 4 бакета в `buildAllSsbo`)
  - `.bench/perf-20261205T055006Z-81921` (r2: без `hsum4Exact`, порог 16 бакетов, экспериментальный zero-copy `DrawClusters::patchClusters`)
  - `.bench/perf-20261205T061059Z-16544` (финал: только подтверждённые улучшения, `drawclusters.cpp` откачен к `main`)

## Цель

Убрать оставшиеся невидимые накладные расходы CPU в Vulkan-записи команд (`VCommandBuffer::handleSync`, `ResourceState`), 25-FPS скелетной интерполяции (`animmath.h::slerp`) и горячем пути частиц (`PfxBucket` / `PfxObjects`) при **нулевых видимых упрощениях** и **100 % побайтовом совпадении 24-часового `npc-day-parity`**.

## Что вошло в финальный дифф (7 файлов, +173 / −52 строки)

1. **Инкрементальный `VCommandBuffer::handleSync` и быстрые пути `ResourceState` (`vcommandbuffer.h/.cpp`, `resourcestate.cpp`):**
   - `handleSync` фильтрует слоты по `lay.active & (sync.read | sync.write)` (`shaderreflection.cpp:458` гарантирует, что каждый `SsboRW` помечен в `sync.write`), пропуская read-only UBO/сэмплеры/текстуры на каждом draw и compute dispatch.
   - Для `PipelineStage::S_Graphics` добавлены битовые маски `bindings.syncedRead` / `bindings.syncedWrite` (сброс в `beginRendering`/`newChunk`/`reset`, очистка бита при реальной смене биндинга в `setBinding`): на 2-м…100-м draw-вызове одного рендер-пасса с неизменными bindless-биндингами `handleSync` выходит за 2 инструкции без обхода и разыменований.
   - В `ResourceState::onUavUsage` добавлен ранний выход при `read==I_None && write==I_None && !host`.
   - В `ResourceState::flush` при `imgState.empty()` (типичный compute-dispatch барьер) пропускаются оба цикла по `imgState` и `std::erase_if`; при непустом `imgState` `std::erase_if` вызывается только при наличии перехода в `ResourceLayout::Default`.

2. **100 % побитовый SIMD (SSE2 / ARM64 NEON без FMA) в `animmath.h::slerp` и прямой `_mm_storeu_ps`/`vst1q_f32` в `AnimSample::detail::normalizeQuat` (`animmath.h`, `animsample.h`):**
   - В `slerp` (25-FPS клипы ходьбы, бега и боя) векторизованы `cosTheta` с точным порядком сложения `((x*x + y*y) + z*z) + w*w`, nlerp (`cosTheta > 0.9995f`) и финальная линейная комбинация `x*kx + z*kz`.
   - В `normalizeQuat` убран промежуточный стек `alignas(16) float out[4]` — запись идёт напрямую в `asset::Quat` (`{w, x, y, z}`).

3. **Оптимизация `PfxBucket` и `PfxObjects` (`pfxbucket.cpp`, `pfxobjects.cpp`):**
   - В `PfxBucket::buildSsbo` дорогие вызовы libm `std::fmod(t, frames)` + `std::floor(f)` заменены на целое извлечение `ti = uint32_t(t); f0 = ti % decl.flipFrames; frac = t - float(ti)`, константы флипбука вынесены за цикл, а лишний первый проход `anyLive` по `block` удалён.
   - В `PfxBucket::preFrameUpdate` для `BufferHeap::Upload` SSBO используется прямой `mappedData()` + `std::memcpy` + `flushMapped` (с fallback на `updateAsync`).
   - В `PfxObjects::preFrameUpdate` при неизменном бакете в слоте (`pb.b == &i`, `decl` неизменяем; при удалении пустого бакета кэш слотов сбрасывается) пропускаются копирование полей `PubDraw` и все вызовы `syncTex` (`tex`, `frames[]`, `trl`).

## Что было проверено и намеренно отброшено по замерам

- **SIMD `hsum4Exact` в `AnimSample::mixWeightedNonZero` (`r1`):** 7 последовательных цепочек `shufps`+`addss` на кость замедлили 10-FPS клипы в `market` на `+4.5%` (`1.458 → 1.523 мс`); после отката в `r2` `market` вернулся к `1.4515 мс (−0.4%)`, а выигрыш `slerp` SIMD в `combat` (`−4.8%..−5.8%`) сохранился.
- **Снижение порога распараллеливания `PfxObjects::buildAllSsbo` с 16 до 4 бакетов (`r1`):** пробуждение пула ради 4–12 мелких бакетов добавило накладные расходы; порог 16 возвращён.
- **Чередующаяся zero-copy запись в `DrawClusters::patchClusters` (`r2`):** запись 4 Б в `p.indices.mappedData()` и 48 Б в `p.data.mappedData()` вперемешку в два разных PCIe Write-Combining буфера вызвала трэшинг WC-буферов и удвоила `clusters_commit` (`0.0485 → 0.1083 мс`, `+123%`). После отката `drawclusters.cpp` `clusters_commit` вернулся к базовому уровню `main` (`0.0478 мс`; сдвиг `+0.011 мс` относительно отчёта Wave 10 вызван PR #2047 в `main`, увеличившим `sizeof(Cluster)` с 32 до 48 Б).

## Замеры и выводы

- В прогонах с сопоставимым CPU P-state (`r1`/`r2`) целевые правки дали воспроизводимый локальный выигрыш:
  - `encode_record`: `−0.5% .. −3.5%` в `market`/`market-walk`/`combat` и до `−11.5%` в `forest` (`encode_shadows −1.0%..−11.1%`, `gbuffer_record −0.4%..−5.4%`);
  - `npc_anim_simplified_far2_in` в `combat` (25-FPS клипы `slerp`): `1.6192 → 1.5251 / 1.5410 мс (−4.8%..−5.8%)`, `npc_anim_full_far2_in`: `−4.2%..−7.4%`;
  - `pfx_prepare`: `−1.8%..−4.7%` в `market`, `market-walk` и `forest`.
- В финальном прогоне `.bench/perf-20261205T061059Z-16544` (после PR #2035/#2044/#2047 на `main`, GPU warm-up до 83 °C): `Active CPU` — `market 2.523 мс (−33.6% к Orig)`, `market-walk 2.486 мс (−33.0%)`, `forest 2.496 мс (−28.6%)`, `combat 2.163 мс (−38.4%)`; `draw_calls` — всего `94–104/кадр`.
- **Инженерный вывод:** после 16 волн CPU-оптимизаций активный CPU в обычных сценах (~600 NPC) составляет ~2.1–2.5 мс (в 3.3× ниже бюджета 8.33 мс при 120 FPS, кадр полностью упирается в GPU 4.1–4.6 мс), а одиночные микро-оптимизации (~10–25 мкс) уже ниже порога межпрогонного джиттера P-state Ryzen (±2–3%). Следующий высокий ROI — масштабный профиль на 10k/100k/1M NPC или оптимизация GPU-проходов.

## Проверки и паритет

- 24-часовой безэкранный `npc-day-parity` на `dev-ubuntu` (`.bench/npc-day-parity-20261205-082528` и `.bench/npc-day-parity-20261205-090043`): **100 % побайтовое совпадение (`cmp` exit 0)** по `npc-day.csv` и `npc-day-events.csv` с эталоном `.bench/npc-day-parity-20261204-101958/`.
- Сборка macOS (`Gothic2Notr`, `engine-platform-link`, `engine-rpg-link`) + все 7 C++-контрактов (вкл. `gothic-instance-storage-contract`, `gothic-render-rig-test` — 38 233 проверки), `engine_layers.py`, `debt.py` и `check.py run --all` (21 тест) — зелёные.
