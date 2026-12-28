# Архитектурный план доведения водопада Ксардаса (`NEWWORLD/4,-4,5,-4`) до уровня фотореализма 9/10 (pre-Block B)

Дата: 2026-12-09  
Статус: архитектурный план на утверждение (реализация кода, шейдеров и ассетов не начата, правила R3 соблюдены).  
Опорные материалы: [`realism-audit.md`](realism-audit.md), [`README.md`](README.md), [`visual-research.md`](visual-research.md), текущие контрольные кадры в [`media/`](media/).

---

## 1. Диагноз и архитектурная карта корневых причин

Анализ текущих рендеров ([`wide-t0.jpg`](media/wide-t0.jpg), [`plunge-t0.jpg`](media/plunge-t0.jpg), [`oblique.jpg`](media/oblique.jpg), [`wide-night.jpg`](media/wide-night.jpg), [`plunge-storyboard-16.jpg`](media/plunge-storyboard-16.jpg), [`wfall_sheet_contact.jpg`](media/wfall_sheet_contact.jpg), [`wfall_splash_fb_contact.jpg`](media/wfall_splash_fb_contact.jpg), [`wfall_mist_fb_contact.jpg`](media/wfall_mist_fb_contact.jpg)) и прямая проверка исходного кода Jivat/пайплайна показали, что все пять структурных дефектов из `realism-audit.md` вызваны не «недокрученными коэффициентами», а конкретными архитектурными разрывами в геометрии, компиляции шейдеров, бэкенде Apple Metal / Vulkan и генерации ассетов Cycles OptiX.

### 1.1 Пять структурных дефектов и подтверждённые в коде первопричины

| # | Визуальный дефект (`realism-audit.md`) | Подтверждённая первопричина в коде и ассетах |
|---|---|---|
| **R1.1** | **Силуэт «двух занавесок для душа»** (`wide-t0.jpg`, `oblique.jpg`): две параллельные прямоугольные ленты с ровными краями и двумя плоскими горизонтальными обрубками наверху на фоне чёрных елей. | 1) `stflip_run_blender.py:188-194, 214-224` сглаживает скалу (`SolidifyCliff` `thickness=1.2`) и задаёт 2 широких прямоугольных `Crest_Inflow_*`.<br>2) `stflip_bake.py:381` добавляет `core_bulge = 0.28 + ...`, выталкивая монолитную сетку `56×68` на **+0.28 м вперёд от скалы** — поток физически не контактирует с выступами и не дробится.<br>3) В `xardas_waterfall.py` нет многопрядной декомпозиции и **отсутствует 3D-воротник буруна (`splash collar`)** у поверхности озера.<br>4) `Jivat/common/graphics/shaders.cpp:553, 562` разрешает `CullMode::NoCull` (`two_sided`) **только для `DrawCommands::Movable`**; `DrawCommands::Landscape` всегда рендерится с `CullMode::Front`, поэтому любые односторонние ленты, повёрнутые краем в `oblique.jpg`, рискуют отсечься. |
| **R1.2** | **«Штрихкод» + белое «конфетти»** (`wide-t0.jpg`, `oblique.jpg`): прямые параллельные вертикальные полосы внутри струй и облако одинаковых белых овалов поверх середины. | 1) `stflip_cycles_render.py:705-755, 1036-1044` (`sim-sheet`/`render-sheet`) рендерит прямой гладкий жёлоб `Rock_Chute` с 17-шаговым линейным размазыванием скорости VDB вместо распада на **сгустки-«кометы» (Rayleigh–Taylor water parcels)**. Панель 4 (`wfall_normal`) в `wfall_sheet_contact.jpg` вообще отрендерилась чёрной.<br>2) `Jivat/shader/materials/main.frag:1233-1277` (`mainWaterfall`) сдвигает `uvBaseA` / `uvBaseB` через `waterDualPhase` (`water_flow.glsl:6-14`) строго линейно вдоль `flowVel` без вихревого `curl/warp`-искажения UV.<br>3) `stflip_bake.py:792-809` спавнит 6 эмиттеров `OWN_WFALL_CASCADE` в воздухе перед листом, а `wfall_cascade_fb` в кадрах 32–63 распадается на равномерную сетку овальных точек («конфетти»). |
| **R1.3** | **Статичная «пластиковая» геометрия** (`plunge-motion.mp4`, `plunge-storyboard-16.jpg`): силуэт замер намертво, двигается только текстура внутри. | 1) **Мёртвый код WPO:** блок `#if defined(WATERFALL) && (MESH_TYPE!=T_PFX)` в `Jivat/shader/materials/vertex_process.glsl:309-349` **никогда не компилируется** ни в один `.vert`/`.mesh` SPIR-V! В `shaders.cpp:701-704` для `Material::Waterfall` выставлено `typeVsM = "_f"`, а в `Jivat/shader/CMakeLists.txt:169, 176` `main_lnd_f` и `main_obj_f` собираются **без `-DWATERFALL`** (`-DWATERFALL` задан только фрагментным шейдерам на строках 231, 244, 264, 265).<br>2) Даже при включении существующий код в `vertex_process.glsl:326-337` использует гладкие чистые синусоиды, а не асимметричные бегущие 3D-бугры сгустков с живым колебанием свободных краёв. |
| **R1.4** | **Проблемы чаши вблизи (`plunge-t0.jpg`)**: абсолютно плоская плоскость озера, «белая льдина» с бритвенным срезом тени, гигантский мутно-серый шар в центре и ватные облачка брызг. | 1) **Нулевое 3D-смещение чаши на Mac и сломанная амплитуда на Vulkan:**<br>— В `Jivat/lib/Tempest/Engine/gapi/metal/mtdevice.mm:548-549` на Apple Metal жёстко зашито `prop.tesselationShader = false;//true;`. Из-за этого `shaders.cpp:762` и `drawcommands.cpp:132` на Mac (`BENCH_HOST=local`) **полностью пропускают `main.tesc`/`main.tese`**, отправляя `OWN_WFALL_XARDAS_BOWL` через `main_lnd_f` (без `-DWATER` и без `-DMATERIAL_MAPS`).<br>— На Vulkan `main.tese` запускается, но: (а) `shaders.cpp:747-749` не добавляет `mapsWater` в `materialMapsGeom` (`main_lnd_f.{tesc,tese}` в `CMakeLists.txt:216-219` без `-DMATERIAL_MAPS`), а `materials_common.glsl:172-179` прячет `L_Sampler` и `L_Orm` под `#if defined(GL_FRAGMENT_SHADER)`; (б) `main.tese:49` считает `amp = wp.waveScale * waveMaxAmplitude * 0.5` без fallback, а `OWN_WFALL_XARDAS_BOWL` наследует `NW_MISC_SWAMPWATER_SEA_01` с `wave_mode == NONE` → **`waveMaxAmplitude == 0.0`**, т.е. `amp == 0.0` даже на Vulkan; (в) даже при передаче нормалей из геометрии `main.frag:1084-1087` (`mainWater`) безусловно перезаписывает `surfNormal = wx.normal;` при `amp > 0.001`.<br>— `xardas_waterfall.py:195-223` не разбивает грубые треугольники ванильной чаши (`~4 м` ребро, `116` треуг. на `928 м²` в `4_-4`), лишая non-tessellated Metal вершин для 3D-волн.<br>2) **Резкий VSM-срез на пене:** `main.frag:1184-1195` (`mainWater`) умножает прямой солнечный свет на бинарный `shadow` без многократного рассеяния внутри аэрированной пены.<br>3) **Гигантский серый шар `OWN_WFALL_MIST`:** `stflip_bake.py:830-839, 1793-1831` ставит 3 эмиттера на `z = 1.45..1.65 м` с гигантскими спрайтами (`255..428 см`), плотным шарообразным флипбуком (`wfall_mist_fb_contact.jpg`) и `dirAngleElev = 78°`, `velAvg = 0.058`.<br>4) **Ватные брызги `OWN_WFALL_SPLASH`:** `stflip_cycles_render.py:1610-1618` смешивает `SplashFoamVol` (`voxel_size=0.060`) с частицами, а `OWN_WFALL_SPLASH` (`130..182 см`, `alpha=170`) выглядит как 4 облака дыма (`wfall_splash_fb_contact.jpg`). |
| **R1.5** | **Слабая интеграция со скалой и незагруженная геометрия** (`oblique.jpg`). | 1) `stflip_bake.py:743-749` генерирует `envelope_trickles_world.obj`, но `xardas_waterfall.py:98-107` **его вообще не загружает**!<br>2) Зоны намокания `wet-zones.d` (`3` грубых цилиндра в `stflip_bake.py:844-864`) не привязаны к реальным уступам и новым прядям (при этом суммарно в мире действует жёсткий лимит `WetZones::MaxZones = 16` в `Jivat/common/graphics/wetzones.h:20` и `WET_ZONE_MAX = 16` в `Jivat/shader/scene.glsl:7`). |

### 1.2 Матрица границ: шейдеры/ассеты vs точечные правки C++/CMake/UBO (R2)

| Подсистема | Достаточно шейдеров / Python / Cycles | Нужна точечная правка C++ / CMake / UBO (и зачем) |
|---|---|---|
| **R1.1: 5–7 прядей, перелив с камнями, 3D-воротник буруна** | `stflip_run_blender.py`, `stflip_bake.py`, `xardas_waterfall.py`, `materials.json`. | **Не требуется** — все новые саб-меши (`strands`, `crown`, `trickles`, `OWN_WFALL_XARDAS_COLLAR`) работают поверх существующего `Material::Waterfall` при условии корректного CCW-обхода в Blender/OBJ/glTF (`VK_FRONT_FACE_CLOCKWISE` + `CullMode::Front` в Jivat) и замкнутых/двустенных сечений под `Landscape` `CullMode::Front`. |
| **R1.2: Сгустки-«кометы», curl-warp, снос конфетти** | `stflip_cycles_render.py` (`sim-sheet`, `render-sheet`, `make-contacts`), `main.frag` (`mainWaterfall` curl-warp), `stflip_bake.py` (удаление `OWN_WFALL_CASCADE`, локальные всплески у полок скалы), `test_stflip_*.py`. | **Опционально / желательно через UBO (`WaterParams`)**: параметр `curlWarp` (чтобы отвязать силу турбулентного закручивания от линейного `flowDistort`, см. §2.6). |
| **R1.3: Живая 3D-геометрия (WPO `WATERFALL`)** | `Jivat/shader/materials/vertex_process.glsl` (новая математика сгустков + пересчёт нормали). | **Обязательно:**<br>1. `Jivat/shader/CMakeLists.txt`: компиляция `main_lnd_wf` и `main_obj_wf` (`-DWATERFALL`).<br>2. `Jivat/common/graphics/shaders.cpp`: машрутизация `Material::Waterfall` `typeVsM = "_wf"` **строго для `Landscape` и `Movable`** (чтобы не сломать `Animated`/`Morph`, где нет `_wf`-вариантов). |
| **R1.4a: 3D-бурун и радиальные 3D-волны чаши (Vulkan + Mac/Metal)** | `Jivat/shader/materials/main.tese`, `vertex_process.glsl`, `main.frag` (`mainWater` сохранение `shInp.normal`), новый общий include `water/water_boil.glsl`, `xardas_waterfall.py` (`bmesh` subdivision чаши до `0.3–0.5 м` для Metal). | **Обязательно:**<br>1. `Jivat/shader/CMakeLists.txt`: добавить `main_lnd_f_orm.{tesc,tese}` (`-DWATER -DMATERIAL_MAPS`) и non-tessellated `main_lnd_w` / `main_lnd_w_orm` (`-DWATER` / `-DWATER -DMATERIAL_MAPS`).<br>2. `Jivat/common/graphics/shaders.cpp`: проброс `mapsWater` в геометрию только там, где это нужно (`Material::Water` на `Landscape`), выбор `main_lnd_f_orm.{tesc,tese}` при `tesselationShader == true` (оставляя VS `main_lnd_f` без `-DWATER` во избежание двойного смещения) и `typeVsM = "_w"` (`main_lnd_w[_orm]`) при `!tesselationShader` (Mac/Metal).<br>3. `Jivat/shader/materials/materials_common.glsl`: открыть `L_Sampler` и `L_Orm` в VS, MS (`-S mesh`) и TESE через `!defined(GL_TESS_CONTROL_SHADER) && !defined(GL_COMPUTE_SHADER)` при `defined(WATER) && defined(MATERIAL_MAPS)` (не используя `GL_MESH_SHADER`, который не определён в `glslangValidator -S mesh`; `DrawCommands::setBindings` в `drawcommands.cpp:217, 225, 230, 241` уже привязывает все биндинги).<br>4. Расширение `WaterParams` (`boilHeightCm`, см. §2.6). |
| **R1.4b: Мягкая тень пены, стелющаяся дымка, жидкие брызги** | `main.frag` (`mainWater` multiple scattering), `stflip_cycles_render.py` (`render-mist`, `sim-splash`/`render-splash`), `stflip_bake.py` (`particles.d/waterfalls.json`, `yaw_deg` в `vobs.d`). | **Опционально / чисто через UBO (`WaterParams`)**: `foamScatter` (управляет силой рассеяния света в тени пены `mainWater`, см. §2.6). Пайплайн `PfxBucket` (`softDepth`, `curl`, `drag`, `stretch`, `VELO`, `flipbook`) уже полностью поддерживает нужные эффекты без правок C++. |
| **R1.5: Прилегание к скале, ручейки, `wet-zones.d`** | `xardas_waterfall.py` (загрузка `envelope_trickles_world.obj`), `stflip_bake.py` (`wet_zones <= 12`). | **Не требуется** (`WetZones` в `wetzones.h:20` `MaxZones = 16`, `sceneglobals.cpp:249-254`, `scene.glsl:7` `WET_ZONE_MAX = 16` и `main.frag:1555-1584` уже работают, если соблюдён лимит `<= 16`). |

---

## 2. Целевая архитектура по всем 5 причинам (R1.1 – R1.5)

### 2.1 R1.1 — Ломаем силуэт «двух занавесок для душа»

1. **Переход от двух широких лент к 5–7 перекрывающимся 3D-прядям (`stflip_run_blender.py`, `stflip_bake.py`):**
   - В `stflip_run_blender.py`: убираем избыточное сглаживание скалы (`SolidifyCliff`: уменьшаем `thickness` до `0.6 м` с `use_even_offset=True` или переносим коллизию на точную тонкую стенку без раздутия выступов вперёд). Заменяем 2 однородных `Crest_Inflow_*` на **3–4 неравномерных разнесённых по глубине и ширине инфлоу**, частично перекрытых естественными камнями-рассекателями.
   - В `stflip_bake.py`: **удаляем** искусственное смещение `+0.28 м` (`core_bulge = 0.28 + ...`) из `build_sheet_layer`. Вместо одного монолитного полотна и одной вуали строим **5–7 независимых 3D-прядей** (2–3 плотных главных языка + 2–3 узких рваных рукава/косы от ударов о скальные полки + 1–2 полупрозрачные внешние вуали брызг):
     - У каждой пряди индивидуальная ширина (`0.55–2.30 м`), сдвинутая высота старта `z_top` (разброс `0.3–1.8 м` внутри расщелины), криволинейная траектория `u_center(v)` и пер-прядный UV-код `v.uv.x = strandId + clamp(localU, 0.002, 0.998)` (где `strandId = 0, 1, ..., 6` постоянен по всему саб-мешу пряди, а `localU` в `[0.002..0.998]` никогда не заворачивается через `fract`) — благодаря этому соседние пряди получают независимую фазу скролла, WPO и точный контроль свободных краёв без использования вершинных цветов (`packedmesh.cpp:144` перезаписывает `vx.color = 0xFFFFFFFF` на `Landscape`).
     - Профиль глубины `d(u, v)` вычисляется с прямым контролем зазора против `collider_rock.obj` (`d_rock(u, z)`): в зонах выступов скалы поток **касается и обтекает камень**, меняет направление вбок/вперёд и расщепляется на нижние рукава.
2. **Каменный перелив сверху (`OWN_WFALL_XARDAS_CROWN` + камни-зубцы):**
   - Вместо горизонтального среза на фоне чёрных елей (`wide-t0.jpg`) на верхней полке формируем нерегулярные мокрые каменные пороги/зубцы (используя существующий PBR-материал `OWN_WFALL_WETROCK_01.TGA` с `wetrock_albedo/normal/orm.dds`), а 3D-языки перелива (`OWN_WFALL_XARDAS_CROWN`) огибают эти камни сверху и с боков: в верхней дуге `fallT < 0.14` вода тёмно-стеклянная (`crestShade`, `aerateRamp`, `roughness ~ 0.10`), и лишь ниже перелома набирает белую пену.
3. **3D-воротник кипящего буруна (`OWN_WFALL_XARDAS_COLLAR`):**
   - В `stflip_bake.py` (`extract`) вокруг реальных центроидов удара главных струй о поверхность озера (`z = -0.35..+1.35 м`) строится замкнутый асимметричный 3D-меш **splash collar** (вспученный наклонённый наружу веер/тор буруна, чья нормаль смотрит вверх и в озеро).
   - Материал `OWN_WFALL_XARDAS_COLLAR.TGA` (`kind: "waterfall"`, отдельная быстрая радиально-восходящая карта `collar_flow.dds` или переиспользование UV-потока снизу вверх и наружу, `soft_edge_cm: 95.0`, `wave_scale: 0.75`) бесшовно сшивает вертикальные пряди с 3D-смещённой чашей `OWN_WFALL_XARDAS_BOWL`.
4. **Совместимость с `CullMode::Front` для `DrawCommands::Landscape` (`vpipeline.cpp:236`, `shaders.cpp:553, 562`):**
   - Так как `two_sided` в движке работает только для `Movable`, а статические чанки мира (`xardas_waterfall.py`) принадлежат `DrawCommands::Landscape` и **всегда отсекают переднюю грань с CW-обходом (`VK_FRONT_FACE_CLOCKWISE` + `CullMode::Front`)**, рендерятся **CCW-треугольники** в координатах мира. Поэтому каждая прядь, ручеёк (`trickles`), перелив (`crown`) и `OWN_WFALL_XARDAS_COLLAR` **обязаны**:
     - иметь строгий единый **CCW-обход треугольников в Blender/OBJ/glTF** (`right_xy × (0, 0, -1) = +flow_xy`, как в `stflip_bake.py:179, 616-617` и `world_bpy.py:41-42`, чтобы нормаль смотрела наружу/к камере);
     - иметь **объёмное/закрытое с боков сечение** (либо выпуклый полуцилиндрический профиль с подогнутыми внутрь скалы боковыми стенками, либо замкнутую двустенную трубку/воротник), чтобы в боковом ракурсе `oblique.jpg` тыльные края прядей никогда не пропадали под `CullMode::Front`.

### 2.2 R1.2 — Устраняем «штрихкод» и белое «конфетти»

1. **Cycles OptiX текстура сгустков-«комет» (Rayleigh–Taylor water parcels) в `stflip_cycles_render.py`:**
   - В `cmd_sim_sheet`: убираем ровную синусоидальную плиту `Rock_Chute` и сплошной широкий `Sheet_Inflow`. Задаём ступенчатый неровный порог с **асимметричными каменными зубцами-рассекателями** наверху + пульсирующий/модулированный по поперечнику приток, чтобы в свободном падении (`Z = 5.5 → 1.8 м`) поток физически рвался неустойчивостью Рэлея–Тейлора на вытянутые капельные массы, жгуты и округлые пенные «головы».
   - В `cmd_render_sheet`:
     - Сокращаем длину размазывания скорости в `_build_whitewater_ribbon_vdb` с 17 шагов (`±80 мс`) до **3–5 коротких шагов (`±18 мс`)** и уменьшаем вертикальный blur с `4.2` до **`1.2–1.6`** вокселя — вместо длинных параллельных ниток-«штрихкода» остаются компактные **пенные головы сгустков** и рваный кружевной шлейф за ними.
     - Комбинируем реконструированную поверхность жидкости (`PAPER_MCF`, атрибут `foam` выше у плотных голов сгустков и ниже в тонких бирюзовых перешейках) с коротким объёмным следом.
     - **Исправляем чёрную панель 4 в `wfall_sheet_contact.jpg`:** проверяем и гарантируем сохранение и валидацию `wfall_normal_vis.png` и `wfall_normal.npy` (в `cmd_render_sheet` нормали снимаются с объединённого меша `Sheet_Liquid` + `ww_norm_mesh` при ненулевой маске `n_alpha > 0.1`, а в `make-contacts` и `test_stflip_cycles.py` проверяется `std(nx) > 0.05`, `std(ny) > 0.05` именно по сохранённой карте нормалей и по визуализации).
2. **Вихревое UV-искажение (`curl / domain-warp`) и пер-прядные UV в `Jivat/shader/materials/main.frag` (`mainWaterfall`):**
   - В начале `mainWaterfall` (`main.frag:1232-1248, 1315`) декодируем пер-прядную координату:
     ```glsl
     const float strandId = floor(shInp.uv.x);
     const float localU   = shInp.uv.x - strandId;
     const float uOff     = fract(strandId * 0.381966);
     ```
     Смещаем базовые `uvBaseA` / `uvBaseB` по `localU + uOff` (`1233–1234`), сэмплируем `textureOrm` (`wfall_flow.dds`) по `vec2(localU, shInp.uv.y)` через `textureGrad(..., dFdx(shInp.uv), dFdy(shInp.uv))` (`1248`) и вычисляем эрозию краёв ленты как `latDist = min(localU, 1.0 - localU);` (`1315`).
   - Перед вызовом `waterDualPhase` (`main.frag:1265-1266`) вычисляем двухчастотное **2D divergence-free (или фазово-сдвинутое вихревое) искажение UV** `uvWarp`:
     ```glsl
     // Нарастающее с падением вихревое искривление потока (0 у гребня -> полная турбулентность к чаше)
     const float tSec     = float(scene.tickCount32 % 1000000u) * 0.001;
     const float warpGain = wp.curlWarp * smoothstep(0.04, 0.72, fallT);
     const vec2  pWarp    = vec2(localU + uOff, shInp.uv.y) * vec2(5.2, 3.6) - vec2(0.0, tSec * wp.flowSpeed * 0.55);
     const vec2  curlOff  = vec2(
       sin(pWarp.y * 2.1 + cos(pWarp.x * 1.9 + tSec * 0.7)),
       cos(pWarp.x * 2.3 - sin(pWarp.y * 1.7 - tSec * 0.5)) * 0.65
     ) * warpGain;
     ```
     (вторая октава с частотой `×2.3` для мелких завихрений и разными сдвигами фаз между слоями `A` и `B`).
   - Градиенты `duvdxA/B`, `duvdyA/B` вычисляем от **неискажённых или сглаженных базовых координат** (или с `clamp` масштаба), передавая их в `textureGrad(..., duvdxA * scene.mipGradScale, duvdyA * scene.mipGradScale)` — это полностью исключает мерцание мип-уровней под TAA при сильном `curlWarp`.
   - Слой `A` и слой `B` получают разные масштабы и направления искажения, чтобы вертикальные волокна скручивались, сходились и рвались на «кометы», а не ехали по рельсам.
3. **Удаление «конфетти» `OWN_WFALL_CASCADE` и замена на удары о скальные полки:**
   - Полностью убираем 6 воздушных эмиттеров `OWN_WFALL_CASCADE` (`stflip_bake.py:792-809`) и сетку овалов `wfall_cascade_fb.dds`.
   - В `stflip_bake.py` (`extract`) вычисляем **реальные точки столкновения прядей со скалой** (`|d_stream(u, z) - d_rock(u, z)| < 0.35 м` в сочетании с градиентом отклонения $\partial d_{\text{rock}}/\partial z$) и спавним только там 3–5 локальных эмиттеров `OWN_WFALL_LEDGE_SPLASH` (использует новый острый жидкий флипбук `wfall_splash_fb.dds`, `softDepth: 30.0`, меньший размер `65–95 см`) + `OWN_WFALL_SPRAY` (`VELO` + `stretch`).
   - Обновляем контракты в `scripts/content/water/test_stflip_bake.py` и `test_stflip_cycles.py` под новый набор эффектов (без `OWN_WFALL_CASCADE` / `wfall_cascade_fb.dds` или с явным удалением legacy-тестов на конфетти).

### 2.3 R1.3 — Оживляем статичную «пластиковую» геометрию (рабочий WPO `WATERFALL`)

1. **Проводка компиляции и выбора пайплайна (обязательный C++/CMake фикс R2):**
   - В `Jivat/shader/CMakeLists.txt` (рядом с `main_lnd_f` / `main_obj_f`, строки 169–176):
     ```cmake
     add_geom_shader(main_lnd_wf "-DMESH_TYPE=0" -DFLAT_NORMAL -DFORWARD -DWATERFALL)
     add_geom_shader(main_obj_wf "-DMESH_TYPE=1" -DFORWARD -DWATERFALL)
     ```
     Макрос `add_geom_shader` (`CMakeLists.txt:95-105`) автоматически сгенерирует 8 SPIR-V вариантов (`_slot.vert`, `_slot.mesh`, `_bindless.vert`, `_bindless.mesh` для `lnd` и `obj`).
   - В `Jivat/common/graphics/shaders.cpp:701-704`:
     ```cpp
     case Material::Waterfall:
       typeVsM = (t==DrawCommands::Landscape || t==DrawCommands::Movable) ? "_wf" : "_f";
       typeFsM = "_wf";
       break;
     ```
     **Критическая защита (guard):** `Static` приводится к `Movable` на строке 534, а `Animated` (`_ani`) и `Morph` (`_mph`) не имеют `_wf`-вариантов, поэтому ограничение `(t==DrawCommands::Landscape || t==DrawCommands::Movable)` гарантирует отсутствие падения поиска SPIR-V, даже если материал `Waterfall` когда-либо попадёт на анимированный меш.
   - `DrawCommands::setBindings` (`drawcommands.cpp:240-241`) уже привязывает `L_WaterParams` в `V_Main` для всех материалов с `alpha == Material::Waterfall`, а `materialMapsGeom` для `Waterfall` остаётся `""` (WPO не требует `L_Orm`, достаточно `waterParams[wfId]` + `v.uv` + `pos`).
2. **Новая математика WPO в `Jivat/shader/materials/vertex_process.glsl:309-349`:**
   - Заменяем текущую тройную синусоиду на **асимметричную трохоидально-каплевую волну сгустков + живое колебание свободных краёв**:
     - Декодируем индекс пряди и локальную поперечную координату чисто из `v.uv.x` (без вершинного цвета):
       ```glsl
       const float strandId = floor(v.uv.x);
       const float localU   = v.uv.x - strandId;
       const float phOff    = strandId * 1.6180339;
       ```
     - Используем фазу по `v.uv.y` со сдвигом `phOff` (чтобы соседние пряди пульсировали несинхронно), ускоряющуюся вниз пропорционально `fallT = clamp(v.uv.y, 0.0, 1.0)` (у гребня медленнее, к подножию быстрее: `yWarp = fallT * (0.65 + 0.55 * fallT)`).
     - Формируем **острые гребни-бугры («кометы»)** вида `pow(0.5 + 0.5 * sin(ph), 1.8) - 0.35`, смещающие вершины наружу вдоль `nDir` (до `wp.waveScale * 32–42 см` в середине падения).
     - Добавляем боковую волну края `side * dS`, усиленную на свободных боковых кромках ленты (`edgeWeight = smoothstep(0.15, 0.45, abs(localU - 0.5))`: ровно `0.0` на оси пряди `localU = 0.5` и `1.0` на её свободных краях), чтобы в `plunge-motion.mp4` и `wide-t0/t1` дышал именно **силуэт**, а не только внутренняя поверхность.
     - Плавная фиксация на гребне (`smoothstep(0.0, 0.08, v.uv.y)`) и под водой (`1.0 - smoothstep(0.92, 1.0, v.uv.y)`), чтобы геометрия никогда не отрывалась от каменного перелива и дна.
     - Пересчитываем `normal` аналитически через частные производные смещения по касательным `upTan` и `side` — динамические блики и Mie-подсветка едут вместе с 3D-буграми!
     - При `wp.waveScale == 0.0` (или `JIVAT_WATER_V2=0`, при котором `waterId == 0u`) WPO полностью выключен — полная обратная совместимость для спокойных/ванильных водопадов.

### 2.4 R1.4 — Лечим чашу водопада вблизи (`plunge-t0.jpg` и `plunge-motion.mp4`)

#### 2.4.1 Настоящие 3D-волны и 3D-бурун чаши на ОБОИХ бэкендах (Vulkan + Apple Metal / Mac)

Ключевой факт платформы: в `Jivat/lib/Tempest/Engine/gapi/metal/mtdevice.mm:548-549` на macOS стоит `prop.tesselationShader = false;//true;`. На Mac (`BENCH_HOST=local`) шейдеры `main.tesc` и `main.tese` **не выполняются вообще** (`shaders.cpp:762`, `drawcommands.cpp:132`). Чтобы 3D-бурун и радиальные 3D-волны работали честно и на Mac (Metal), и на Linux/Windows (Vulkan), реализуем единую архитектуру на двух ветках без двойного смещения:

1. **Подразбиение геометрии чаши (`scripts/content/world/xardas_waterfall.py:195-223`):**
   - Сейчас `OWN_WFALL_XARDAS_BOWL` переиспользует грубые треугольники `NW_MISC_SWAMPWATER_SEA_01` (~4 м ребро, `116` треугольников в `4_-4` и `24` в `5_-4`). На non-tessellated Metal при таком шаге 3D-волны невозможны физически.
   - В `xardas_waterfall.py` после отбора `bowl_faces` выполняем `bmesh.ops.subdivide_edges(...)` над внутренними рёбрами чаши до характерной длины ребра **~0.35–0.50 м** (порядка 3–4 уровней деления в центре и плавным переходом к периметру), затем `bmesh.ops.triangulate(...)`.
   - **Критические инварианты `RegionContext` (`scripts/content/world/world_region_bpy.py:53-70`):**
     - Нельзя делить или двигать рёбра на внешней границе региона (`border_layer = ctx.border_layer(bm)`: не передавать в `subdivide_edges` рёбра, у которых обе вершины имеют `v[border_layer] == 1`).
     - После `subdivide_edges` и `triangulate` немедленно вызвать `ctx.mark_new(bm, new_verts)` для всех вновь созданных вершин (присваивает `_VERTEX = -1` и corner `_FEATURE = -1`), так как `bmesh` по умолчанию интерполирует эти атрибуты от старых вершин и ломает проверку целостности.
     - Передать `bmesh.ops.subdivide_edges` соседние смежные треугольники перехода на периметре (или разрешить `subdivide_edges` автоматически разбить примыкающие грани с последующей `triangulate`), чтобы на границе `OWN_WFALL_XARDAS_BOWL` и `NW_MISC_SWAMPWATER_SEA_01` не возникло ни одного T-junction и `open_edges new == 0`.
2. **CMake и C++ маршрутизация (`Jivat/shader/CMakeLists.txt`, `Jivat/common/graphics/shaders.cpp`):**
   - В `CMakeLists.txt`:
     - Для tessellation-ветки (Vulkan):
       ```cmake
       add_shader(main_lnd_f_orm_slot.tesc      materials/main.tesc "-DMESH_TYPE=0" -DWATER -DMATERIAL_MAPS)
       add_shader(main_lnd_f_orm_slot.tese      materials/main.tese "-DMESH_TYPE=0" -DWATER -DMATERIAL_MAPS)
       add_shader(main_lnd_f_orm_bindless.tesc  materials/main.tesc "-DMESH_TYPE=0" -DBINDLESS -DWATER -DMATERIAL_MAPS)
       add_shader(main_lnd_f_orm_bindless.tese  materials/main.tese "-DMESH_TYPE=0" -DBINDLESS -DWATER -DMATERIAL_MAPS)
       ```
       (сохраняем прежние `main_lnd_f_{slot,bindless}.{tesc,tese}` для режима `!opts.doMaterialMaps`).
     - Для non-tessellated ветки (Apple Metal / без аппаратной тесселяции):
       ```cmake
       add_geom_shader(main_lnd_w     "-DMESH_TYPE=0" -DFLAT_NORMAL -DFORWARD -DWATER)
       add_geom_shader(main_lnd_w_orm "-DMESH_TYPE=0" -DFLAT_NORMAL -DFORWARD -DWATER -DMATERIAL_MAPS)
       ```
   - В `shaders.cpp:697-773`:
     - Разделяем `mapsWaterFrag = pt==T_Main && (alpha==Material::Water || alpha==Material::Waterfall)` и `mapsWaterGeom = pt==T_Main && alpha==Material::Water && t==DrawCommands::Landscape` (чтобы не требовать несуществующие `_orm` варианты для `Waterfall` и для `Water` на `Movable` вроде воды в котлах `turbidity`!).
     - При `mat.isTesselated() && device.properties().tesselationShader && t==DrawCommands::Landscape` (Vulkan):
       - `.vert` остаётся `main_lnd_f{bindless}.vert.sprv` (без `-DWATER` — 0% риска двойного смещения!);
       - `.tesc` и `.tese` берут `materialMapsGeom` (`main_lnd_f_orm.{tesc,tese}` при `opts.doMaterialMaps`, иначе `main_lnd_f.{tesc,tese}`).
     - При `!device.properties().tesselationShader && alpha==Material::Water && t==DrawCommands::Landscape` (Apple Metal / Mac):
       - `typeVsM = "_w"`, а `materialMapsGeom` добавляет `"_orm"` при `opts.doMaterialMaps` → выбирается `main_lnd_w_orm_{bindless,slot}.{mesh,vert}.sprv`!
       - `Water` на `Movable` (`t==DrawCommands::Movable`, например котлы) остаётся на `typeVsM = "_f"` (`main_obj_f`), сохраняя полную работоспособность.
3. **Доступ к `bowl_flow.dds` в вершинном, mesh и tese шейдерах (`materials_common.glsl:172-179`):**
   - Важная особенность компиляции: `glslangValidator -S mesh` **не определяет** макрос `GL_MESH_SHADER`, а в `main.vert:11-15` заголовок `materials_common.glsl` включается до `#extension GL_EXT_mesh_shader : enable`. Чтобы биндинги работали одинаково и в `.vert`, и в `.mesh`, и в `.tese`, расширяем `#if` вокруг `L_Sampler` и `L_Orm` (оставляя `L_Diffuse` и `L_Normal` только во фрагментном шейдере):
     ```glsl
     #if defined(MAT_UV) && (defined(GL_FRAGMENT_SHADER) || (!defined(GL_TESS_CONTROL_SHADER) && !defined(GL_COMPUTE_SHADER) && defined(WATER) && defined(MATERIAL_MAPS)))
     layout(binding = L_Sampler) uniform sampler samplerMain;
     #if defined(MATERIAL_MAPS) && (defined(GBUFFER) || defined(WATER) || defined(WATERFALL)) && (MESH_TYPE!=T_PFX)
     layout(binding = L_Orm)     uniform texture2D textureOrm[];
     #endif
     #endif
     ```
     Это гарантированно открывает `L_Sampler` и `L_Orm` в VS, MS (`-S mesh`) и TESE, исключая TESC (`GL_TESS_CONTROL_SHADER`) и compute-шейдеры. `DrawCommands::setBindings` (`drawcommands.cpp:217, 225, 230, 241`) уже привязывает `L_Sampler`, `L_Orm` и `L_WaterParams` для `Material::Water` в `V_Main` при `opts.doMaterialMaps`.
4. **Общий GLSL-помощник `Jivat/shader/water/water_boil.glsl` и сохранение нормали в `mainWater`:**
   - **Вызывается из `main.tese` (Vulkan) и `vertex_process.glsl` (`#if defined(WATER) && (MESH_TYPE!=T_PFX)` на Metal):**
   - **Фикс `waveMaxAmplitude == 0.0`:** повторяем логику `main.frag:1082`:
     ```glsl
     const float baseAmp = waveMaxAmplitude > 0.0 ? waveMaxAmplitude * 0.5 : 18.0;
     const float amp     = wp.waveScale * baseAmp;
     ```
   - **Чтение `bowl_flow.dds` через `textureLod(..., 0.0)`** (обязательно `textureLod`, так как в VS/MS/TESE нет неявных производных экрана):
     ```glsl
     #if defined(MATERIAL_MAPS)
     if((wp.flags & WF_HAS_FLOW) != 0u &&
        uv.x >= 0.0 && uv.x <= 1.0 && uv.y >= 0.0 && uv.y <= 1.0) {
       #if defined(BINDLESS)
         nonuniformEXT uint tId = bucketId;
       #else
         const uint tId = 0u;
       #endif
       const vec4 flow = textureLod(sampler2D(textureOrm[tId], samplerMain), uv, 0.0);
       ...
     }
     #endif
     ```
   - **3D-вспучивание буруна, радиальные 3D-волны и корректные производные нормали:**
     - `bowlEdge = flow.a` (1.0 в ядре удара струй, плавно убывает к 0 на периметре `outer_taper`, поэтому на внешней границе чаши смещение строго `0.0` — **ноль швов между чанками**).
     - `foamDen = flow.b` и направление `flowVel = flow.rg * 2.0 - 1.0`.
     - **3D Boil Dome:** в ядре удара (`pow(bowlEdge, 1.8) * smoothstep(0.15, 0.85, foamDen)`) поднимаем поверхность на `boilH` (`wp.boilHeightCm`, целевое значение `~35–60 см`) с бегущими вверх/наружу турбулентными 3D-буграми (3 некратные гармоники от `pos.xz` и `t`).
     - **Радиальные 3D-волны:** `distCore = 1.0 - bowlEdge`, концентрические гребни `cos(distCore * 34.0 - t * 6.8) * 0.65 + cos(distCore * 62.0 - t * 10.4) * 0.35`, амплитуда `10–24 см`, затухающая у центра и на внешнем крае (`smoothstep(0.02, 0.18, bowlEdge) * smoothstep(0.02, 0.18, distCore)`).
     - **Корректный пересчёт 3D-нормали (без экранных производных `dFdx(uv)`):** в VS/MS/TESE нельзя брать мировые конечные разности по `uv`-зависимым величинам `bowlEdge`/`foamDen` без якобиана UV. Поэтому:
       1) для процедурных волн по `pos.xz` (и для фазовых гармоник `boil`/`wave`) в `water_boil.glsl` считаем **аналитические мировые производные по `pos.xz`** и комбинируем с `w.normal` из `gerstner_wave.glsl`;
       2) наклон самого огибающего купола `bowl_flow.dds` оцениваем либо через `textureLodOffset(..., ivec2(±1, 0))` в UV-пространстве с матрицей UV-базиса чаши (`flow_xy`, `right_xy`), либо через макро-наклон уже смещённой позиции `normalize(cross(dFdy(shInp.pos), dFdx(shInp.pos)))` в `mainWater`, чтобы блики и отражения неба точно повторяли 3D-купол буруна!
   - **Критическое исправление в `mainWater` (`main.frag:1084-1087`):** сейчас `mainWater` безусловно затирает `surfNormal = wx.normal;` при `amp > 0.001` (для `OWN_WFALL_XARDAS_BOWL` `amp = 0.46 * 18.0 = 8.28`), что **уничтожило бы 3D-нормаль буруна от VS/MS/TESE**. В `main.frag:1084-1087` переходим от перезаписи к **композиции касательного возмущения** мелких волн `wx.normal` поверх `macroN = normalize(shInp.normal)` (с сохранением наклона 3D-буруна и радиальных 3D-волн).
   - В `main.tesc` проверяем плотность тесселяции на Vulkan: текущая формула `tessFactor` (`main.tesc:22-25`) даёт до `16×` на ребро экрана; при желании можно добавить мягкий `clamp(factor, minTess, MAX_OUTER)` для бакета с `waterId != 0u`, чтобы крупные треугольники вблизи камеры гарантированно получали ≥ 8 уровней.

#### 2.4.2 Многократное рассеяние в пене `mainWater` (убираем «белую льдину над чёрной ямой»)

В `Jivat/shader/materials/main.frag:1178-1196`:
- Причина бритвенного среза тени — прямое умножение солнечной компоненты на скаляр `shadow` (`line 1184`). В реальной трёхмерной пене фотоны многократно рассеиваются внутри пузырьков на несколько дециметров за границу геометрической тени скалы.
- Заменяем прямой `shadow` для пены и подводного свечения пузырьков на:
  ```glsl
  const float scatterK   = wp.foamScatter; // ~0.72 для чаши водопада, 0.0 по умолчанию
  const float foamShadow = mix(shadow, max(shadow, 0.28 + 0.14 * wrapSun),
                               smoothstep(0.20, 0.88, flowFoam) * scatterK);
  const float subShadow  = mix(shadow, max(shadow, 0.24), smoothstep(0.10, 0.70, rawFlowFoam) * scatterK);
  ```
- В затенённой части пены добавляем мягкий объёмный голубовато-бирюзовый отскок и wrap-рассеяние неба (`mix(vec3(0.42, 0.64, 0.78), vec3(0.90, 0.94, 0.98), foamShadow)`), а для чистой воды и зеркального блика GGX (`line 1203`) оставляем строгий неискажённый `shadow` — тени от скал на гладкой воде остаются чёткими, а резкая «ледяная полка» на пене исчезает.

#### 2.4.3 Низкая прозрачная стелющаяся дымка (`OWN_WFALL_MIST` + `wfall_mist_fb.dds`)

1. **Новый Cycles OptiX атлас `render-mist` (`stflip_cycles_render.py:1310-1470`):**
   - Убираем плотное белое сферическое ядро (`dens_ramp` `To Max = 2.6` + `rad_map` сфера `0.84..0.22` + `vdb_mat` `1.65`, из-за которых в `wfall_mist_fb_contact.jpg` каждая клетка — яркий плотный круг).
   - Формируем **вытянутые по горизонтали, рваные тонкие пряди водяной взвеси**: сплющенная геометрия домена (`z` сжато в `0.45×`, горизонтальная вытянутость), низкая оптическая плотность (`To Max <= 0.75`), 4D-турбулентная эрозия краёв с неравномерными прозрачными «окнами», сохранение реального мягкого альфа-диапазона без искусственного задирания яркости краёв.
2. **Новая настройка `OWN_WFALL_MIST`, пер-эмиттерный `yaw_deg` и `softDepth` (`stflip_bake.py`):**
   - Опускаем эмиттеры с `z = 1.45..1.65 м` к **линии воды (`z = 0.35..0.60 м`)**, распределяя 4–5 эмиттеров по дуге переднего края буруна (наружу от центра кадра).
   - **Исправляем фиксированный `"yaw_deg": 0.0` в `stflip_bake.py:1851-1860`:** так как несколько эмиттеров ссылаются на один эффект `OWN_WFALL_MIST`, в `extract` вычисляем и сохраняем для каждого эмиттера индивидуальный `yaw_deg` (направленный радиально наружу по дуге от центроида удара), а `pack` записывает его в `vobs.d/xardas_waterfall.json` — это даёт честный веерный выдув пара по поверхности озера.
   - Размер спрайтов уменьшаем с `255 -> 428 см` до **`110 -> 190 см`** (`visSizeStart_S: "110 110"`, `visSizeEndScale: 1.75`), снижаем `visAlphaStart` с `62` до **`30..42`** (эффективная плотность на экране `~0.12–0.20`), увеличиваем `ppsValue: 16..20`, а направление меняем с почти вертикального `dirAngleElev: 78°` на **стелющееся горизонтально по озеру** (`dirAngleElev: 12°`, `dirAngleElevVar: 12°`, `dirAngleHead: 0.0`, `dirAngleHeadVar: 28°` вокруг пер-эмиттерного `yaw_deg`, `velAvg: 0.24`, `drag: 0.65`, лёгкий `curl`).
   - Устанавливаем **`softDepth: 30.0` (`25..40 см`)** вместо `90–120 см`: при высоте эмиттера `0.35..0.60 м` и размере `110..190 см` слишком большой `softDepth` гасил бы всю нижнюю половину спрайтов прямо над зеркалом воды, тогда как `25..40 см` мягко растворяет сам стык с озером и оставляет стелющуюся дымку читаемой.
   - В итоге туман стелется тонкой полупрозрачной дымкой по глади озера, **не перекрывая** 3D-бурун, кружевную пену и жидкие всплески в центре `plunge-t0.jpg`.

#### 2.4.4 Резкие жидкие вырывающиеся брызги (`OWN_WFALL_SPLASH`, `wfall_splash_fb.dds`, `OWN_WFALL_SPRAY`)

1. **Чисто жидкий рендер `sim-splash` / `render-splash` (`stflip_cycles_render.py:911-1013, 1477-1633`):**
   - В `cmd_sim_splash`: оставляем `st.create_surface = False` (мешинг всех частиц внутри симуляции включал бы и нисходящие дуги `vel.z < 0`, дающие арки-«зонтики»), повышаем разрешение до `128–144` и делаем лепестки более узкими/рваными.
   - В `cmd_render_splash`: **полностью удаляем** `SplashFoamVol` (`voxel_size=0.060` + `_build_whitewater_ribbon_vdb`, который и создавал белые ватные облака в `wfall_splash_fb_contact.jpg`!). Вместо объёмного дыма рендерим только отфильтрованные восходящие струи (`m_fast`: `vel.z > 0.45`, `spd > 1.8`):
     1) реконструированный по кадрам для `pos[m_fast]` 3D-меш разрывающихся жидких языков (`reconstruct_surface` запускается **отдельно и последовательно** на `pos[m_fast]` с `_cap_cupy_vram(3.5)` и принудительным освобождением CuPy memory pool до старта Cycles OptiX, чтобы суммарный `delta VRAM <= 5.5 GiB` в `monitor_vram` никогда не нарушался) с краевой белой пеной;
     2) тонкие вытянутые вдоль скорости капли `_build_whitewater_streak_mesh(..., dx=dx*0.30, stretch_scale=1.35)` с острыми глянцевыми бликами (не круглые шарики).
   - **Исправление чёрной рефракции на прозрачном фоне:** при `film_transparent = True` (`stflip_cycles_render.py:313`) и отсутствии фона `_make_refractive_splash_material()` (`Transmission Weight = 0.82`) преломляет чёрную пустоту (что уже видно по тёмным пятнам в `wfall_cascade_fb_contact.png`). В `cmd_render_splash` включаем `scene.cycles.film_transparent_glass = True` **плюс** используем светлый бело-голубой шейдинг с высоким SSS/спекуляром (ограниченный `Transmission Weight <= 0.35` или светлый sky/aqua reflection backdrop с исключением в альфа-канале), чтобы жидкие языки оставались светящимися и стеклянными без чёрного преломления.
   - Убираем сильное размытие jitter (`0.04 + 0.18 * t_age`), чтобы капли сохраняли чёткие баллистические траектории и нити-лигаменты.
2. **Параметры PFX (`stflip_bake.py` → `particles.d/waterfalls.json`):**
   - `OWN_WFALL_SPLASH`: `visSizeStart_S: "75 75"`, `visSizeEndScale: 1.35`, `visAlphaStart: 215`, `softDepth: 30.0`, `fps: 48.0`, `once: True`, `velAvg: 0.22`, `dirAngleElev: 72°`, спавн у воротника буруна (`z = 0.25..0.40 м`).
   - `OWN_WFALL_SPRAY`: `visOrientation_S: "VELO"`, `stretch: 0.14`, `minPixels: 2.0`, `visSizeStart_S: "12 12"`, `visSizeEndScale: 1.15`, `velAvg: 0.55`, `flyGravity_S: "0 -0.00095 0"` (запрет совмещения `stretch` и `flipbook`/`minPixels` в `particlecontent.cpp:390, 396` соблюдён — у `SPRAY` нет `flipbook`, хотя `minPixels` несовместим только с `flipbook`, а `stretch` совместим с `VELO` и `minPixels`).

### 2.5 R1.5 — Интеграция со скалой, `wet-zones.d` и чистый мост к Блоку Б

1. **Загрузка всех слоёв и ручейков в `scripts/content/world/xardas_waterfall.py`:**
   - Подключаем загрузку `envelope_trickles_world.obj` (уже генерируется в `stflip_bake.py`, но игнорируется `xardas_waterfall.py`!), всех сгенерированных прядей (`envelope_strands_world.obj` / попрядных OBJ), `envelope_crown_world.obj` (+ каменных зубцов перелива), `envelope_veil_world.obj` и `envelope_collar_world.obj` (`OWN_WFALL_XARDAS_COLLAR`).
   - Все новые меши проверяются на отсутствие открытых невидимых тыльных сторон при `CullMode::Front` и корректный экспорт в чанк `4_-4` (`ctx.chunk_layer`, `ctx.mark_new`, `ctx.allow_open`).
2. **Локальное намокание скал (`wet-zones.d` ≤ `WetZones::MaxZones` / `WET_ZONE_MAX`):**
   - В `stflip_bake.py`: заменяем 3 общих цилиндра на **8–10 точных зон намокания**: вдоль каждой крупной пряди, на **полках удара скалы** (вокруг точек `OWN_WFALL_LEDGE_SPLASH`), на верхнем переливе и на береговой кромке вокруг чаши.
   - Строгий контроль бюджета: в `Jivat/common/graphics/wetzones.h:20` (`WetZones::MaxZones = 16`) и `Jivat/shader/scene.glsl:7` (`WET_ZONE_MAX = 16`) жёстко задан лимит на весь загруженный мир! Поэтому в `stflip_bake.py` и тесте `test_stflip_bake.py` фиксируем жёсткий инвариант `len(wet_zones) <= 12` (оставляя запас минимум 4 слота под другие водопады Хориниса), с проверкой отсутствия превышения `WetZones::MaxZones` / `WET_ZONE_MAX = 16`.
3. **Мост к Блоку Б (реальная симуляция ST-FLIP / heightfield в Jolt):**
   - Все изменения в C++ и GLSL (`main_lnd_wf`/`main_obj_wf` WPO, `main_lnd_f_orm.tese` + `main_lnd_w_orm` с `water_boil.glsl`, `curlWarp` и `foamScatter` в `main.frag`) **полностью универсальны, управляются данными** (`WaterParams` SSBO, `flow` DDS, `v.uv`) и не содержат ни одной захардкоженной координаты Ксардаса.
   - При переходе к Блоку Б динамический симулятор Jolt / GPU сможет обновлять текстуру/буфер потока или вершины/инстансы того же самого материала `Material::Water` / `Material::Waterfall`, не выбрасывая ни одного шейдера или пайплайна из Этапа 1/2.
   - Переключатель `JIVAT_WATER_V2=0` / `[INTERNAL] waterV2=0` остаётся полностью рабочим для отката.

### 2.6 Расширение `WaterParams` (`watermaterial.h` / `scene.glsl`): 64 байта vs 80 байт

Текущий `WaterMaterial::GpuParams` (`Jivat/common/graphics/watermaterial.h:54-75`) и зеркальный `struct WaterParams` (`Jivat/shader/scene.glsl:245-265`) занимают **64 байта std430** и имеют лишь **1 свободный 4-байтный слот** (`uint32_t padding = 0;`).

Для раздельного, физически чистого управления новыми механизмами нужны **3 независимых скалярных параметра** (помимо `padding`):
1. `curlWarp` (`float`, JSON `curl_warp`, `[0.0 .. 2.0]`, по умолчанию `0.0` для обратной совместимости; `0.26–0.34` для прядей водопада) — сила турбулентного искажения UV в `mainWaterfall`, независимая от `flow_distort`.
2. `boilHeightCm` (`float`, JSON `boil_height_cm`, `[0.0 .. 250.0]`, по умолчанию `0.0`; `45.0–58.0` для `OWN_WFALL_XARDAS_BOWL`) — высота 3D-буруна и радиальных 3D-волн в `water_boil.glsl`, независимая от `wave_scale` обычного озера/моря.
3. `foamScatter` (`float`, JSON `foam_scatter`, `[0.0 .. 1.0]`, по умолчанию `0.0`; `0.72–0.80` для `OWN_WFALL_XARDAS_BOWL`) — доля многократного рассеяния света внутри затенённой пены в `mainWater`.

**Архитектурное решение:**
- Один 4-байтный слот `padding` не вмещает 3 параметра без сомнительной упаковки в half-float. Поскольку `WaterParams` передаётся через `StorageBuffer` (`std430`), а не через ограниченный push-constant, **расширяем `WaterMaterial::GpuParams` и `scene.glsl:WaterParams` на один 16-байтный блок (64 → 80 байт)**:
  - Слот 15 (`bytes 60..63`): `float curlWarp = 0.f;` (на месте старого `padding`).
  - Слоты 16..19 (`bytes 64..79`): `float boilHeightCm = 0.f;`, `float foamScatter = 0.f;`, `uint32_t pad0 = 0;`, `uint32_t pad1 = 0;`.
  - В `watermaterial.h`: `static_assert(sizeof(GpuParams)==80);`.
  - В `Jivat/tests/water_material_test.cpp:96`: обновить `static_assert(sizeof(WaterMaterial::GpuParams)==80, ...)` и добавить тесты парсинга, валидации границ и `packGpu` для `curl_warp`, `boil_height_cm`, `foam_scatter` (включая отбраковку невалидных значений).
  - В `WaterMaterial::parse` (`watermaterial.h:210-221`): все три поля опциональны со значением по умолчанию `0.0f` — все существующие `materials.json` и тесты работают без изменений.

---

## 3. Поэтапный план реализации и матрица изменений по файлам (Фазы 0 → 3)

Реализация выполняется строго последовательно по фазам с обязательным гейтом проверки после каждой фазы:

```
Фаза 0 (C++ / CMake / UBO / GLSL)
   └─► Gate 0: build Gothic2Notr + gothic-water-material-test + content-convert --self-test
         │
         ▼
Фаза 1 (Cycles OptiX на dev-ubuntu, RTX 3090, delta VRAM <= 5.5 GiB)
   └─► Gate 1: pytest test_stflip_cycles.py + осмотр contact sheets (sheet, splash_fb, mist_fb)
         │
         ▼
Фаза 2 (Многопрядная 3D-геометрия, удары о полки, PFX, subdivision чаши, staging pack)
   └─► Gate 2: pytest test_stflip_bake.py + world_edit.py build-region + check-particles + check-vob-layer
         │
         ▼
Фаза 3 (Локальный бенч на Mac + приёмка по 4 ракурсам, plunge-motion.mp4 и WATER_V2=0)
```

### Фаза 0 — Инфраструктура движка и шейдеров (C++ / CMake / UBO / GLSL)

| Файл | Планируемые изменения |
|---|---|
| `Jivat/common/graphics/watermaterial.h` | Добавить поля `curlWarp`, `boilHeightCm`, `foamScatter` в `Params`, парсинг `curl_warp`, `boil_height_cm`, `foam_scatter` в `parse()`, расширить `GpuParams` до 80 байт (`static_assert(sizeof(GpuParams)==80)`), заполнить в `packGpu()`. |
| `Jivat/shader/scene.glsl` | Расширить `struct WaterParams` (строки 245–265) до 80 байт `std430`, зеркально `GpuParams`. |
| `Jivat/tests/water_material_test.cpp` | Обновить `static_assert(sizeof(WaterMaterial::GpuParams)==80)`, добавить проверки `curl_warp`, `boil_height_cm`, `foam_scatter` (валидные, граничные, невалидные значения, `packGpu`). |
| `Jivat/shader/CMakeLists.txt` | 1) Добавить `add_geom_shader(main_lnd_wf "-DMESH_TYPE=0" -DFLAT_NORMAL -DFORWARD -DWATERFALL)` и `add_geom_shader(main_obj_wf "-DMESH_TYPE=1" -DFORWARD -DWATERFALL)`.<br>2) Добавить `main_lnd_f_orm_{slot,bindless}.{tesc,tese}` (`-DWATER -DMATERIAL_MAPS`).<br>3) Добавить `add_geom_shader(main_lnd_w "-DMESH_TYPE=0" -DFLAT_NORMAL -DFORWARD -DWATER)` и `add_geom_shader(main_lnd_w_orm "-DMESH_TYPE=0" -DFLAT_NORMAL -DFORWARD -DWATER -DMATERIAL_MAPS)`. |
| `Jivat/common/graphics/shaders.cpp` | 1) Строки 701–704: `typeVsM = (t==DrawCommands::Landscape || t==DrawCommands::Movable) ? "_wf" : "_f";` для `Material::Waterfall`.<br>2) Для `Material::Water` на `DrawCommands::Landscape`: при `!device.properties().tesselationShader` ставить `typeVsM = "_w"`, при `tesselationShader` оставлять `typeVsM = "_f"` (без `-DWATER` в VS).<br>3) Строки 747–749: `mapsWaterGeom = pt==T_Main && alpha==Material::Water && t==DrawCommands::Landscape`; `materialMapsGeom = opts.doMaterialMaps && (mapsMain || mapsDepth || mapsWaterGeom) ? "_orm" : "";` (сохраняя `_f` / `_w` fallback без `_orm`).<br>4) Строки 762–773: использовать `main_lnd_f` для `.vert` и `main_lnd_f{materialMapsGeom}` для `.tesc`/`.tese`. |
| `Jivat/shader/materials/materials_common.glsl` | Строки 172–179: открыть `L_Sampler` и `L_Orm` в VS, MS (`-S mesh`) и TESE через `!defined(GL_TESS_CONTROL_SHADER) && !defined(GL_COMPUTE_SHADER) && defined(WATER) && defined(MATERIAL_MAPS) && defined(MAT_UV)` (без опоры на `GL_MESH_SHADER`). |
| `Jivat/shader/water/water_boil.glsl` *(новый)* | Общая GLSL-функция `applyWaterBoilAndWaves(...)`: `waveMaxAmplitude` fallback (`18.0`), `textureLod(sampler2D(textureOrm[tId], samplerMain), uv, 0.0)`, 3D-бурун по `bowlEdge` × `boilHeightCm`, радиальные 3D-волны наружу по `1.0 - bowlEdge`, композиция с `gerstner_wave.glsl` и аналитический пересчёт производных по `pos.xz` (без `dFdx(uv)` / мировых конечных разностей для `uv`-зависимого `bowl_flow`, плюс `textureLodOffset` UV-наклон или `dFdx(shInp.pos)` в фрагменте). |
| `Jivat/shader/materials/main.tese` | Подключить `water/water_boil.glsl`, заменить расчёт `amp` на fallback + вызов `applyWaterBoilAndWaves` (ветка Vulkan tessellation). |
| `Jivat/shader/materials/main.tesc` | При `waterId != 0u` гарантировать достаточный минимум разбиения рядом с камерой (в пределах аппаратных `MAX_INNER=16`, `MAX_OUTER=16`). |
| `Jivat/shader/materials/vertex_process.glsl` | 1) Переработать блок `WATERFALL` (строки 309–349) под асимметричные трохоидальные волны сгустков-«комет» + живой край (`strandId = floor(v.uv.x)`, `localU = v.uv.x - strandId`, `edgeWeight = smoothstep(0.15, 0.45, abs(localU - 0.5))`, фазовый сдвиг `strandId * 1.6180339`) + аналитическую нормаль.<br>2) Добавить `#if defined(WATER) && (MESH_TYPE!=T_PFX)` с вызовом `applyWaterBoilAndWaves` (сработает только в `main_lnd_w[_orm]` на Apple Metal / non-tessellated путях, без двойного смещения на Vulkan). |
| `Jivat/shader/materials/main.frag` | 1) `mainWaterfall` (1233–1277, 1315): декодировать `strandId = floor(shInp.uv.x)`, `localU = shInp.uv.x - strandId`, `uOff = fract(strandId * 0.381966)`; подать `localU + uOff` в `uvBaseA`/`uvBaseB`, сэмплировать `textureOrm` в `vec2(localU, shInp.uv.y)` через `textureGrad(..., dFdx(shInp.uv), dFdy(shInp.uv))`, считать `latDist = min(localU, 1.0 - localU)`, и добавить двухчастотное вихревое `curl/warp`-искажение UV (`wp.curlWarp`, нарастание по `fallT`).<br>2) `mainWater` (1084–1087): не перезаписывать `surfNormal = wx.normal;` при `amp > 0.001` — накладывать касательное возмущение `wx.normal` поверх `normalize(shInp.normal)` (сохраняя 3D-нормаль буруна и радиальных волн из VS/MS/TESE).<br>3) `mainWater` (1178–1196): многократное рассеяние света в пене (`wp.foamScatter`) — смягчение жёсткого VSM `shadow` среза + холодный голубовато-бирюзовый отскок в тени. |

- **Гейт 0:** сборка `Gothic2Notr`, `gothic-water-material-test`, `content-convert`; прогон `./Jivat/build/jivat/gothic-water-material-test` и `./Jivat/build/jivat/content-convert --self-test` (все тесты и SPIR-V компиляция включая `main_lnd_w_orm_{slot,bindless}.mesh` и `main_lnd_wf_*.mesh` должны пройти с 0 ошибок).

### Фаза 1 — Перегенерация Cycles OptiX ассетов (`dev-ubuntu`, RTX 3090)

| Файл | Планируемые изменения |
|---|---|
| `scripts/content/water/stflip_cycles_render.py` | 1) `cmd_sim_sheet` + `cmd_render_sheet`: рваный ступенчатый порог + пульсирующий инфлоу для Rayleigh–Taylor распада на «кометы», сокращение размазывания VDB до 3–5 шагов (`blur=1.2..1.6`), `wfall_normal` / `wfall_normal_vis.png` с реальным 3D-рельефом сгустков (устранение чёрной панели 4).<br>2) `cmd_sim_splash` + `cmd_render_splash`: `create_surface=False` в `sim-splash`, полное удаление `SplashFoamVol` (`voxel_size=0.060`), последовательный мешинг отфильтрованного `pos[m_fast]` (`_cap_cupy_vram` + очистка CuPy-пула до старта Cycles в рамках `delta VRAM <= 5.5 GiB`) + острые капли-лигаменты + `film_transparent_glass = True` / светлый фон-отскок без чёрного преломления.<br>3) `cmd_render_mist`: низкоплотный (`To Max <= 0.75`), сплющенный горизонтально, рваный wispy пар (убираем яркий плотный круг).<br>4) Убрать зависимость от `wfall_cascade_fb` («конфетти») в `pack-dds` и `make-contacts` (или сделать опциональной, не требуемой пайплайном). |
| `scripts/content/water/test_stflip_cycles.py` | Обновить `REQUIRED_DDS` и проверки под обновлённый набор DDS (удалить требование `wfall_cascade_fb.dds`, добавить проверку контраста сгустков, ненулевой дисперсии `wfall_normal.dds` и низкой пиковой плотности/рваности `wfall_mist_fb.dds` / резкости `wfall_splash_fb.dds`). |

- **Гейт 1:** `pytest -v scripts/content/water/test_stflip_cycles.py` + визуальная приёмка контактных листов `wfall_sheet_contact.jpg` (видимые кометы-сгустки + не-чёрная нормаль в панели 4 + бесшовность 2×2), `wfall_splash_fb_contact.jpg` (жидкие острые всплески без ваты и без чёрных пустот рефракции), `wfall_mist_fb_contact.jpg` (полупрозрачная рваная горизонтальная дымка).

### Фаза 2 — Многопрядная геометрия, удары о полки, PFX и сборка staging

| Файл | Планируемые изменения |
|---|---|
| `scripts/content/water/stflip_run_blender.py` | Смягчить `SolidifyCliff` (`thickness=0.6`), настроить 3–4 неравномерных разнесённых инфлоу вместо 2 широких прямоугольных полос; опционально пересимулировать кэш Ксардаса на `dev-ubuntu`. |
| `scripts/content/water/stflip_bake.py` | 1) `extract`: убрать `core_bulge + 0.28 м`; сгенерировать **5–7 перекрывающихся прядей** (прилегающих к `collider_rock.obj` с **CCW-обходом в Blender/OBJ/glTF** и замкнутыми/подвёрнутыми боками под `CullMode::Front`, кодируя UV каждой пряди как `v.uv.x = strandId + clamp(localU, 0.002, 0.998)`), неровный каменный перелив `crown` с зубцами, **3D-воротник буруна `envelope_collar_world.obj` (`OWN_WFALL_XARDAS_COLLAR`)** и **ручейки `envelope_trickles_world.obj`**.<br>2) Извлечь реальные координаты столкновения потока с полками `collider_rock.obj` → эмиттеры `OWN_WFALL_LEDGE_SPLASH` + `OWN_WFALL_SPRAY`; **удалить все 6 `OWN_WFALL_CASCADE`**.<br>3) Переставить `OWN_WFALL_MIST` на `z = 0.35..0.60 м` с индивидуальным `yaw_deg` наружу для каждого эмиттера в `hotspots.json` → `vobs.d/xardas_waterfall.json`, `softDepth: 30.0`, `110..190 см`, `visAlphaStart: 34`; обновить `OWN_WFALL_SPLASH` / `OWN_WFALL_SPRAY`.<br>4) Нарезать 8–10 точных зон намокания (`len(wet_zones) <= 12`, с запасом до `WetZones::MaxZones` / `WET_ZONE_MAX = 16`).<br>5) `pack`: добавить `OWN_WFALL_XARDAS_COLLAR.TGA`, `OWN_WFALL_XARDAS_TRICKLE.TGA`, параметры `curl_warp`, `boil_height_cm`, `foam_scatter` в `materials.json`, обновить `particles.d/waterfalls.json` и `vobs.d/xardas_waterfall.json` (записывая вычисленный `yaw_deg`), скопировать все новые `.obj` в `baked/`. |
| `scripts/content/world/xardas_waterfall.py` | 1) Загрузить все пряди, `envelope_veil_world.obj`, `envelope_crown_world.obj`, `envelope_trickles_world.obj` и `envelope_collar_world.obj` (`OWN_WFALL_XARDAS_COLLAR`).<br>2) Подразбить `OWN_WFALL_XARDAS_BOWL` через `bmesh.ops.subdivide_edges` + `triangulate` до шага **~0.35–0.50 м** с защитой `ctx.border_layer(bm)` и вызовом `ctx.mark_new(bm, ...)` (без T-junction и без `open_edges new > 0`). |
| `scripts/content/water/test_stflip_bake.py` | Обновить проверки под 5–7 прядей, `envelope_collar_world.obj`, `envelope_trickles_world.obj`, удаление `OWN_WFALL_CASCADE`, `OWN_WFALL_LEDGE_SPLASH`, параметры `curl_warp`/`boil_height_cm`/`foam_scatter` и лимит `len(wet_zones) <= 12`. |

- **Гейт 2:**
  - `pytest -v scripts/content/water/test_stflip_bake.py`
  - `python3 scripts/content/world/world_edit.py build-region xardas-waterfall-block-a --set xardas-waterfall --region NEWWORLD/4,-4,5,-4 --edit scripts/content/world/xardas_waterfall.py --base "$BASE"` (проверить `open_edges new=0`, `verify-cooked-world passed`)
  - `content-convert check-particles "$BASE" "$STAGE"`
  - `content-convert check-vob-layer "$BASE/worlds/NEWWORLD" "$STAGE/worlds/NEWWORLD/vobs.d/xardas_waterfall.json" "$STAGE"`

### Фаза 3 — Локальная проверка и визуально-динамическая приёмка на Mac

- Запуск локального бенча `waterfall-xardas-look` (после сборки движка — с актуальным бинарником на Mac) и проверка:
  1) 4 ракурсов: `wide-t0.jpg`, `plunge-t0.jpg`, `oblique.jpg`, `wide-night.jpg`;
  2) динамики: `plunge-motion.mp4` и 16-кадровой раскадровки `plunge-storyboard-16.jpg` (реальное колебание силуэта WPO, движение комет, живые 3D-волны чаши, горизонтально сдуваемая лёгкая дымка);
  3) регрессии `JIVAT_WATER_V2=0` (ванильный рендер без ошибок и без порчи `~/.local/share/gothic-ai/content`).

---

## 4. Ограничения инфраструктуры и безопасности (R3)

1. **Единственный целевой каталог staging для записи контента/JSON/запечённых чанков:**  
   `~/.local/share/gothic-ai/content-staging/xardas-waterfall`
2. **Строгий запрет записи в боевой контент:**  
   `~/.local/share/gothic-ai/content` — **никогда не изменять** (контролируется функцией `check_staging_root()` в `stflip_bake.py` и `stflip_cycles_render.py`).
3. **Путь к базе игры (`catalog_version=8`, `nsb=3`):**  
   `/Volumes/shared/gothic-ai/base/fab0e9d2b263c7399a8cac19ab729e091b053a3aa33c2c19ac2cf4b7c258038b`
4. **Команда локального визуального бенча на Mac (~50 с):**
   ```bash
   JIVAT_BASE=/Volumes/shared/gothic-ai/base/fab0e9d2b263c7399a8cac19ab729e091b053a3aa33c2c19ac2cf4b7c258038b \
   JIVAT_WATER_V2=1 \
   JIVAT_CONTENT="$HOME/.local/share/gothic-ai/content-staging/xardas-waterfall" \
   WORLD=NEWWORLD.ZEN BENCH_HOST=local NO_BUILD=1 \
   scripts/bench.sh waterfall-xardas-look <out_dir>
   ```
   *(Примечание: при первом прогоне после правок C++/шейдеров на Фазе 0 сначала пересобирается локальный билд движка, затем `NO_BUILD=1` использует уже собранный `Gothic2Notr`.)*
5. **Правило GPU и тяжёлого Blender (`dev-ubuntu`):**
   - Blender 5.2.5 LTS + ST-FLIP + Cycles OptiX запускаются **исключительно на `dev-ubuntu`** (RTX 3090, 24 GiB). Тяжёлые Blender-симуляции, Cycles и нейросети на MacBook **не запускаются**.
   - Жёсткий потолок видеопамяти: **`delta VRAM <= 5.5 GiB`** (обеспечивается `CUPY_GPU_MEMORY_LIMIT` и контекстом `monitor_vram(max_delta_gib=5.5)` в `stflip_cycles_render.py`).
   - **Нельзя трогать** работающие прод-сервисы и контейнеры (`systemd` / Docker) на `dev-ubuntu` (согласно `~/.config/gothic-ai/AGENTS.local.md`).

---

## 5. Конкретные критерии приёмки уровня 9/10 (Acceptance Criteria)

Приёмка считается пройденной **только при одновременном выполнении всех критериев** по кадрам `waterfall-xardas-look`, видео `plunge-motion.mp4`, контактным листам Cycles, юнит-тестам и валидаторам:

### 5.1 Визуальные и динамические критерии по 5 дефектам

| Дефект / Категория | Объект проверки | Жёсткие критерии приёмки (9/10) |
|---|---|---|
| **1. Силуэт и гребень (R1.1)** | `wide-t0.jpg`, `oblique.jpg` | - **5–7 различимых перекрывающихся 3D-прядей** разной ширины, глубины и высоты начала (никаких двух одинаковых прямоугольных «занавесок»).<br>- **Ноль плоских горизонтальных обрубков** на фоне чёрных елей: вода естественно перетекает через мокрые каменные уступы и зубцы перелива.<br>- В обоих ракурсах (`wide-t0` и `oblique`) виден объёмный **3D-воротник буруна (`OWN_WFALL_XARDAS_COLLAR`)**, соединяющий падающие пряди с озером. |
| **2. Текстура «комет», curl-warp и без «конфетти» (R1.2)** | `wfall_sheet_contact.jpg`, `wide-t0.jpg`, `oblique.jpg` | - В `wfall_sheet_contact.jpg`: видны отчётливые **сгустки-«кометы»** (плотные яркие округлые головы `> 0.85` с рваными шлейфами и тёмно-бирюзовыми промежутками `< 0.45`), бесшовность 2×2 без крестового стыка, и **полноценная не-чёрная панель 4 (`wfall_normal`)** (`std(nx), std(ny) > 0.05`).<br>- В кадре `wide-t0.jpg` / `oblique.jpg`: струи изгибаются и закручиваются турбулентным `curl-warp` (никакого параллельного вертикального «штрихкода»).<br>- **Ноль белого «конфетти» в воздухе:** `OWN_WFALL_CASCADE` удалён; всплески в середине обрыва (`OWN_WFALL_LEDGE_SPLASH`) привязаны строго к реальным контактам потока со скальными полками. |
| **3. Живая 3D-геометрия WPO (R1.3)** | `plunge-motion.mp4`, `plunge-storyboard-16.jpg`, `wide-t0.jpg`/`wide-t1.jpg` | - Шейдеры `main_lnd_wf` / `main_obj_wf` активно выполняют WPO в `vertex_process.glsl`.<br>- По кадрам `plunge-motion.mp4` и разнице `wide-t0` vs `wide-t1` видно, что **сам 3D-силуэт прядей дышит**: края смещаются вбок, а вниз бегут 3D-волны-бугры с динамическими бликами (а не просто скролл текстуры по застывшей пластиковой поверхности). |
| **4. Чаша вблизи, тень, дымка и брызги (R1.4)** | `plunge-t0.jpg`, `plunge-motion.mp4`, `wfall_splash_fb_contact.jpg`, `wfall_mist_fb_contact.jpg` | - **3D-волны и 3D-бурун чаши на Mac (Metal) и Vulkan:** на крупном плане `plunge-t0.jpg` и в `plunge-motion.mp4` видны реальный 3D-подъём кипящего буруна (`+35..60 см`) у воротника и расходящиеся наружу радиальные 3D-волны (`+10..24 см`), никаких плоских полигонов и никакого шва на границе чанков.<br>- **Мягкая тень пены:** на пене чаши нет резкой чёрной диагональной линии среза («белой льдины над чёрной ямой»); в тени виден мягкий голубовато-бирюзовый отскок рассеянного света при сохранении чёткой тени на гладкой воде.<br>- **Дымка (`OWN_WFALL_MIST`):** низкая (`z < 1.2 м`), полупрозрачная (`effective alpha ~ 0.12–0.20`), стелющаяся горизонтально по озеру — **ноль гигантского серого шара**, перекрывающего центр кадра.<br>- **Брызги (`OWN_WFALL_SPLASH` + `SPRAY`):** в `wfall_splash_fb_contact.jpg` и `plunge-t0.jpg` видны резкие стеклянно-пенные жидкие языки и быстрые капли-дуги, без ватных дымных комков. |
| **5. Скала, ночь и инженерная чистота (R1.5)** | `oblique.jpg`, `wide-night.jpg` | - `oblique.jpg`: пряди и `envelope_trickles_world.obj` плотно огибают скалу, `WetZones` (`<= 12` зон, суммарно по миру `<= WetZones::MaxZones` / `WET_ZONE_MAX = 16`) дают мокрый глянец именно на полках и вдоль прядей; под `Landscape` `CullMode::Front` ни одна грань силуэта не пропадает.<br>- `wide-night.jpg`: струи, пена и дымка естественно уходят в серебристо-лунный тон, не светятся ярче освещённой земли и не имеют фиолетовой засветки. |

### 5.2 Обязательные автоматические тесты и валидаторы

1. **Движок и UBO (`WaterParams`):**
   - `./Jivat/build/jivat/gothic-water-material-test` — **100% passed** (включая `sizeof(GpuParams) == 80`, парсинг `curl_warp` / `boil_height_cm` / `foam_scatter`, границы и `Material::Waterfall` контракты).
   - `./Jivat/build/jivat/content-convert --self-test` — **passed**.
2. **Cycles OptiX и ST-FLIP пайплайн:**
   - `pytest -v scripts/content/water/test_stflip_cycles.py` — **passed** (включая проверки `DXT5`/`DXT5nm`, `std(nx/ny) > 0.05`, 2px border `alpha == 0`, C1-непрерывность шва, отсутствие `make_waterfall_detail_maps` / `periodic_fbm_2d`).
   - `pytest -v scripts/content/water/test_stflip_bake.py` — **passed** (включая проверку сохранности Cycles `.dds`, наличие прядей/воротника/ручейков, отсутствие `OWN_WFALL_CASCADE`, наличие `OWN_WFALL_LEDGE_SPLASH`, `len(wet_zones) <= 12`).
3. **Запекание мира, VOB и PFX:**
   - `world_edit.py build-region xardas-waterfall-block-a --set xardas-waterfall --region NEWWORLD/4,-4,5,-4 --edit scripts/content/world/xardas_waterfall.py --base "$BASE"` → `open_edges new=0`, `verify-cooked-world passed`.
   - `content-convert check-particles "$BASE" "$STAGE"` → **valid**.
   - `content-convert check-vob-layer "$BASE/worlds/NEWWORLD" "$STAGE/worlds/NEWWORLD/vobs.d/xardas_waterfall.json" "$STAGE"` → **valid**.
4. **Откат и изоляция окружения:**
   - Прогон `JIVAT_WATER_V2=0` завершается без ошибок и корректно возвращает legacy-рендер.
   - `~/.local/share/gothic-ai/content` остаётся полностью нетронутым; `scripts/check.py run` проходит чисто.
